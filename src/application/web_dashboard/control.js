'use strict';

const references = {
  outlet1: {flow: 49, duty: 65},
  outlet2: {flow: 21, duty: 42}
};

const inletSlope = 1.66214;
const inletIntercept = -69.56428;
const inletMinFlow = inletSlope * 65 + inletIntercept;
const inletMaxFlow = inletSlope * 100 + inletIntercept;

function estimatedDuty(pump, flow) {
  if (pump === 'inlet') return (flow - inletIntercept) / inletSlope;
  const reference = references[pump];
  return flow * reference.duty / reference.flow;
}

function flowSettings(pump, target) {
  if (pump !== 'group') return {[pump]: target};
  return {inlet: target, outlet1: 0.7 * target, outlet2: 0.3 * target};
}

function updateEstimate(form) {
  const input = form.elements.namedItem('flow');
  const target = input.valueAsNumber;
  const pump = form.dataset.pump;
  const output = form.querySelector('[data-estimate]');
  input.setCustomValidity('');
  if (!input.validity.valid || !Number.isFinite(target)) {
    output.textContent = 'Enter a valid target flow.';
    return;
  }
  const flows = flowSettings(pump, target);
  if (flows.inlet !== undefined && (flows.inlet < inletMinFlow || flows.inlet > inletMaxFlow)) {
    const message = 'Enter an inlet target from 38.5 to 96.6 mL/min (65–100% calibrated PWM).';
    input.setCustomValidity(message);
    output.textContent = message;
    return;
  }
  if (Object.entries(flows).some(([name, flow]) => name !== 'inlet' && estimatedDuty(name, flow) > 100)) {
    const message = 'This flow would require more than 100% PWM.';
    input.setCustomValidity(message);
    output.textContent = message;
    return;
  }
  output.textContent = pump === 'group'
    ? 'Inlet PWM · ' + estimatedDuty('inlet', flows.inlet).toFixed(1) + '% | Outlet 1 · ' + flows.outlet1.toFixed(1) + ' mL/min | Outlet 2 · ' + flows.outlet2.toFixed(1) + ' mL/min'
    : 'Estimated PWM · ' + estimatedDuty(pump, target).toFixed(1) + '%';
}

document.querySelectorAll('form[data-pump]').forEach(form => {
  form.addEventListener('input', () => updateEstimate(form));
  updateEstimate(form);
});


document.querySelectorAll('[data-picker]').forEach(select => {
  const section = select.closest('section');
  const panels = section.querySelectorAll('[data-setting]');
  function selectPanel() {
    panels.forEach(panel => {
      panel.classList.toggle('unselected', panel.dataset.setting !== select.value);
    });
  }
  select.addEventListener('change', selectPanel);
  selectPanel();
  select.closest('label').classList.add('ready');
});

const configuration = document.getElementById('configuration-choice');
const sections = document.querySelectorAll('[data-configuration]');
function selectConfiguration() {
  sections.forEach(section => {
    section.classList.toggle('unselected', section.dataset.configuration !== configuration.value);
  });
}
configuration.addEventListener('change', selectConfiguration);
selectConfiguration();
document.getElementById('mobile-configuration').classList.add('ready');

const byId = id => document.getElementById(id);
const runButtons = document.querySelectorAll('form[data-action] button:not([type="button"]), #read-voltages, #pump-calibration-form button, #export-pump-csv');
const stopButtons = document.querySelectorAll('[data-stop]');
const pumpNames = ['inlet', 'outlet1', 'outlet2'];
const calibrationCommands = {
  'Save anode pH calibration': 'anode',
  'Save cathode pH calibration': 'cathode',
  'Save reference point': 'turb'
};
const session = (crypto.getRandomValues(new Uint32Array(1))[0] || 1).toString(16).padStart(8, '0');
let password = '';
let unlocked = false;
let operation = false;
let savedTicket = 0;
let resultDeadline = 0;
let generation = 0;

let calibrationFeedback = 'command-status';

function showMessage(text, target = 'command-status') {
  byId(target).textContent = text;
}

function setAccess(state) {
  unlocked = state;
  runButtons.forEach(button => { button.disabled = !state || operation || Boolean(savedTicket); });
  stopButtons.forEach(button => { button.disabled = !password; });
}

async function send(command, key = password) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 2500);
  try {
    const response = await fetch('/api/control', {
      method: 'POST', cache: 'no-store', body: command, signal: controller.signal,
      headers: {'X-Reactor-Key': key, 'X-Reactor-Session': session,
        'X-Reactor-Generation': generation.toString(16).padStart(8, '0')}
    });
    if (!response.ok) throw new Error(await response.text());
    return command === 'status' ? await response.json() : await response.text();
  } finally {
    clearTimeout(timer);
  }
}

function showVoltages(result) {
  for (const sensor of ['anode_ph', 'cathode_ph', 'turb']) {
    const value = result[sensor + '_mv'];
    const voltage = Number.isFinite(value) ? value.toFixed(1) + ' mV' : 'Unavailable';
    byId(sensor + '-voltage').textContent = voltage + ' · ' + result[sensor + '_status'];
  }
  const dialog = document.querySelector('dialog');
  if (!dialog.open) dialog.showModal();
}

function showStatus(status) {
  generation = status.generation;
  byId('control-state').textContent = status.state + (status.lease ? ' · Web run active' : '');
  pumpNames.forEach((name, index) => {
    const duty = status.duties[index];
    byId('duty-' + name).textContent = duty > 0 ? 'Commanded on · ' + duty.toFixed(1) + '%' : 'Off';
  });
  if (savedTicket && status.ticket === savedTicket) {
    savedTicket = 0;
    showMessage(status.message, calibrationFeedback);
    if (status.has_sample) showVoltages(status);
  } else if (savedTicket && Date.now() >= resultDeadline) {
    savedTicket = 0;
    showMessage('Calibration result unavailable. Check the current settings before retrying.', calibrationFeedback);
  }
  setAccess(true);
}

async function refreshControl() {
  if (password) {
    try {
      const key = password;
      const status = await send('status', key);
      if (password === key) showStatus(status);
    } catch {
      byId('control-state').textContent = 'Control connection unavailable';
      setAccess(false);
    }
  }
  setTimeout(refreshControl, 850);
}

byId('access').addEventListener('submit', async event => {
  event.preventDefault();
  const field = event.currentTarget.elements.namedItem('password');
  try {
    const candidate = field.value;
    const status = await send('status', candidate);
    password = candidate;
    field.value = '';
    showStatus(status);
    showMessage('');
  } catch (error) {
    showMessage(error.message || 'Could not unlock controls.');
  }
});

async function submit(command, feedback = 'command-status') {
  if (!unlocked || operation || savedTicket) return;
  operation = true;
  setAccess(unlocked);
  try {
    const response = await send(command);
    if (command.startsWith('cal ') || command.startsWith('point ')) {
      calibrationFeedback = feedback;
      savedTicket = Number(response);
      resultDeadline = Date.now() + 12000;
      showMessage('Calibration request queued.', feedback);
    } else {
      showMessage(response, feedback);
    }
  } catch (error) {
    showMessage(error.message || 'Could not send command.', feedback);
  } finally {
    operation = false;
    setAccess(unlocked);
  }
}

document.querySelectorAll('form[data-action]').forEach(form => {
  form.addEventListener('submit', event => {
    event.preventDefault();
    if (form.dataset.pump) {
      const pump = form.dataset.pump === 'group' ? 'all' : form.dataset.pump;
      const flow = form.elements.namedItem('flow').valueAsNumber;
      const seconds = form.elements.namedItem('duration').valueAsNumber;
      submit('run ' + pump + ' ' + flow + ' ' + seconds);
    } else {
      const operation = calibrationCommands[form.dataset.action];
      const values = Array.from(form.querySelectorAll('input'), input => input.valueAsNumber);
      if (operation) submit('cal ' + operation + ' ' + values.join(' '));
    }
  });
});
byId('read-voltages').addEventListener('click', () => submit('cal read'));
stopButtons.forEach(button => button.addEventListener('click', async () => {
  try {
    showMessage(await send('stop ' + button.dataset.stop));
  } catch (error) {
    showMessage(error.message || 'Could not confirm STOP.');
  }
}));

const pumpFeedback = 'pump-calibration-status';
byId('pump-calibration-form').addEventListener('submit', event => {
  event.preventDefault();
  const fields = event.currentTarget.elements;
  const pump = fields.namedItem('pump').value;
  const duty = fields.namedItem('duty');
  if (!duty.reportValidity()) return;
  if (event.submitter?.value === 'save') {
    const flow = fields.namedItem('flow');
    if (!Number.isFinite(flow.valueAsNumber) || !flow.reportValidity()) {
      showMessage('Enter the measured flow before saving.', pumpFeedback);
      return;
    }
    submit('point ' + pump + ' ' + duty.valueAsNumber + ' ' + flow.valueAsNumber, pumpFeedback);
    return;
  }
  const duration = fields.namedItem('duration');
  if (duration.reportValidity()) {
    submit('pwm ' + pump + ' ' + duty.valueAsNumber + ' ' + duration.valueAsNumber, pumpFeedback);
  }
});

byId('export-pump-csv').addEventListener('click', async () => {
  try {
    const csv = await send('pump-csv');
    const url = URL.createObjectURL(new Blob([csv], {type: 'text/csv;charset=utf-8'}));
    const link = document.createElement('a');
    link.href = url;
    link.download = 'pump-calibration.csv';
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 30000);
    showMessage('Pump calibration CSV downloaded.', pumpFeedback);
  } catch (error) {
    showMessage(error.message || 'Could not export pump calibration.', pumpFeedback);
  }
});

setAccess(false);
refreshControl();

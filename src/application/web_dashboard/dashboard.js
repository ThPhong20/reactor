'use strict';

const element = id => document.getElementById(id);
const show = (id, text, style = '') => {
  const field = element(id);
  field.textContent = text;
  field.className = style;
};

const format = (number, digits, unit = '') =>
  Number.isFinite(number) ? number.toFixed(digits) + unit : '—';

function showSensor(id, value, status) {
  show(id, value);
  show(id + '-status', status, status === 'Calibrated' ? 'good' :
    status === 'Voltage only' ? '' : 'warn');
}

function showSample(sample, statusOverride) {
  const status = key => statusOverride || sample[key + '_status'];
  showSensor('ph', format(sample.ph, 2), status('ph'));
  showSensor('ec', format(sample.ec, 3), status('ec'));
  const volts = Number.isFinite(sample.turb_mv) ? sample.turb_mv / 1000 : null;
  showSensor('turb', format(volts, 3), status('turb'));
  show('ph-mv', format(Number.isFinite(sample.ph_mv) ? sample.ph_mv / 1000 : null, 3, ' V'));
  show('ec-temp', format(sample.ec_temp_c, 1, ' °C (manual)'));
}

// Abort a stalled request before scheduling another poll.
async function requestJson(url, timeout) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), timeout);
  try {
    const response = await fetch(url, {signal: controller.signal, cache: 'no-store'});
    if (!response.ok) throw new Error('HTTP ' + response.status);
    return await response.json();
  } finally {
    clearTimeout(timer);
  }
}

async function refresh() {
  try {
    const {state, uptime_ms, fresh, sample} = await requestJson('/api/latest', 2500);
    show('connection', 'Connected', 'good');
    show('reactor-state', state, state === 'FAULT' ? 'warn' : '');
    show('sample-age', sample ? format((uptime_ms - sample.sampled_at_ms) / 1000, 1, ' s') : '—');
    const override = !sample ? 'Waiting for sample' : fresh ? '' : 'Stale reading';
    showSample(fresh ? sample : {}, override);
  } catch {
    show('connection', 'Disconnected', 'warn');
    show('reactor-state', '—');
    show('sample-age', '—');
    showSample({}, 'Connection lost');
  } finally {
    setTimeout(refresh, 1000);
  }
}

element('export').addEventListener('click', async () => {
  element('export').disabled = true;
  show('export-status', 'Preparing workbook…');
  try {
    const records = await requestJson('/api/history', 6000);
    if (records.length === 0) {
      show('export-status', 'No readings are available yet.');
      return;
    }
    const url = URL.createObjectURL(createWorkbook(records));
    const link = document.createElement('a');
    link.href = url;
    link.download = 'reactor-readings.xlsx';
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 30000);
    show('export-status', 'Exported ' + records.length + ' readings.');
  } catch {
    show('export-status', 'Export failed. Check the connection and retry.', 'warn');
  } finally {
    element('export').disabled = false;
  }
});

refresh();

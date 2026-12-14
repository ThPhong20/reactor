'use strict';

// The browser builds the workbook from the bounded history snapshot.
const columns = [
  ['Sample', 'sequence'], ['Time since boot (ms)', 'sampled_at_ms'],
  ['pH', 'ph'], ['pH board output (mV)', 'ph_mv'], ['pH status', 'ph_status'],
  ['EC25 (mS/cm)', 'ec'], ['EC board output (mV)', 'ec_mv'], ['EC status', 'ec_status'],
  ['EC manual temperature (°C)', 'ec_temp_c'],
  ['Turbidity board output (mV)', 'turb_mv'], ['Turbidity status', 'turb_status']
];

const spreadsheetNs = 'http://schemas.openxmlformats.org/spreadsheetml/2006/main';
const documentRel = 'http://schemas.openxmlformats.org/officeDocument/2006/relationships';
const packageRel = 'http://schemas.openxmlformats.org/package/2006/relationships';
const officeType = 'application/vnd.openxmlformats-officedocument.spreadsheetml';

function worksheetRow(values, index) {
  const cells = values.map((value, column) => {
    const ref = String.fromCharCode(65 + column) + index;
    if (Number.isFinite(value)) return `<c r="${ref}"><v>${value}</v></c>`;
    if (typeof value !== 'string') return '';
    const escaped = value.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;');
    return `<c r="${ref}" t="inlineStr"><is><t>${escaped}</t></is></c>`;
  });
  return `<row r="${index}">${cells.join('')}</row>`;
}

function createWorkbook(records) {
  const rows = [worksheetRow(columns.map(([title]) => title), 1)];
  records.forEach((record, index) => rows.push(
    worksheetRow(columns.map(([, key]) => record[key]), index + 2)
  ));
  return zipWorkbook({
    '[Content_Types].xml': `<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
      <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
      <Override PartName="/xl/workbook.xml" ContentType="${officeType}.sheet.main+xml"/>
      <Override PartName="/xl/worksheets/sheet1.xml" ContentType="${officeType}.worksheet+xml"/>
    </Types>`,
    '_rels/.rels': `<Relationships xmlns="${packageRel}">
      <Relationship Id="rId1" Type="${documentRel}/officeDocument" Target="xl/workbook.xml"/>
    </Relationships>`,
    'xl/workbook.xml': `<workbook xmlns="${spreadsheetNs}" xmlns:r="${documentRel}">
      <sheets><sheet name="Sensor readings" sheetId="1" r:id="rId1"/></sheets>
    </workbook>`,
    'xl/_rels/workbook.xml.rels': `<Relationships xmlns="${packageRel}">
      <Relationship Id="rId1" Type="${documentRel}/worksheet" Target="worksheets/sheet1.xml"/>
    </Relationships>`,
    'xl/worksheets/sheet1.xml': `<worksheet xmlns="${spreadsheetNs}"><sheetData>${rows.join('')}</sheetData></worksheet>`
  });
}

function crc32(bytes) {
  let crc = 0xffffffff;
  for (const byte of bytes) {
    crc ^= byte;
    for (let bit = 0; bit < 8; ++bit) {
      crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
    }
  }
  return (crc ^ 0xffffffff) >>> 0;
}

// All five parts use ZIP method 0. The fixed layouts below follow PKWARE APPNOTE.
function zipEntry(name, data, offset) {
  const checksum = crc32(data);
  const local = new DataView(new ArrayBuffer(30));
  local.setUint32(0, 0x04034b50, true);
  local.setUint16(4, 10, true); // ZIP 1.0, stored
  local.setUint16(12, 0x0021, true); // DOS date: 1980-01-01
  local.setUint32(14, checksum, true);
  local.setUint32(18, data.length, true);
  local.setUint32(22, data.length, true);
  local.setUint16(26, name.length, true);

  const directory = new DataView(new ArrayBuffer(46));
  directory.setUint32(0, 0x02014b50, true);
  directory.setUint16(4, 10, true);
  // Shared fields run from "version needed" through "extra field length".
  new Uint8Array(directory.buffer).set(new Uint8Array(local.buffer, 4), 6);
  directory.setUint32(42, offset, true);
  return {local: local.buffer, directory: directory.buffer};
}

function zipWorkbook(parts) {
  const encoder = new TextEncoder();
  const entries = [];
  const directory = [];
  let offset = 0;
  let directorySize = 0;
  for (const [path, content] of Object.entries(parts)) {
    const name = encoder.encode(path);
    const data = encoder.encode(content);
    const entry = zipEntry(name, data, offset);
    entries.push(entry.local, name, data);
    directory.push(entry.directory, name);
    offset += entry.local.byteLength + name.length + data.length;
    directorySize += entry.directory.byteLength + name.length;
  }

  const end = new DataView(new ArrayBuffer(22));
  const count = Object.keys(parts).length;
  end.setUint32(0, 0x06054b50, true);
  end.setUint16(8, count, true);
  end.setUint16(10, count, true);
  end.setUint32(12, directorySize, true);
  end.setUint32(16, offset, true);
  return new Blob([...entries, ...directory, end.buffer], {type: officeType + '.sheet'});
}

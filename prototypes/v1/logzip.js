'use strict';
// ZIP store format for the small synthetic review files; no filesystem access.
function prototypeLogZip(files) {
 const encoder = new TextEncoder(), parts = [], directory = [];
 const table = Array.from({length: 256}, (_, value) => {
  for (let i = 0; i < 8; ++i) value = value & 1 ? 0xedb88320 ^ (value >>> 1) : value >>> 1;
  return value >>> 0;
 });
 let offset = 0;
 const header = size => { const bytes = new Uint8Array(size); return {bytes, view: new DataView(bytes.buffer)}; };
 for (const file of files) {
  const name = encoder.encode(file.path), data = encoder.encode(file.text);
  let crc = 0xffffffff;
  for (const byte of data) crc = table[(crc ^ byte) & 255] ^ (crc >>> 8);
  crc = (crc ^ 0xffffffff) >>> 0;
  const local = header(30);
  local.view.setUint32(0, 0x04034b50, true); local.view.setUint16(4, 20, true);
  local.view.setUint16(6, 0x0800, true); local.view.setUint16(12, 0x21, true);
  local.view.setUint32(14, crc, true); local.view.setUint32(18, data.length, true);
  local.view.setUint32(22, data.length, true); local.view.setUint16(26, name.length, true);
  parts.push(local.bytes, name, data);
  const central = header(46);
  central.view.setUint32(0, 0x02014b50, true); central.view.setUint16(4, 20, true);
  central.view.setUint16(6, 20, true); central.view.setUint16(8, 0x0800, true);
  central.view.setUint16(14, 0x21, true); central.view.setUint32(16, crc, true);
  central.view.setUint32(20, data.length, true); central.view.setUint32(24, data.length, true);
  central.view.setUint16(28, name.length, true); central.view.setUint32(42, offset, true);
  directory.push(central.bytes, name);
  offset += 30 + name.length + data.length;
 }
 const directorySize = directory.reduce((sum, part) => sum + part.length, 0), end = header(22);
 end.view.setUint32(0, 0x06054b50, true); end.view.setUint16(8, files.length, true);
 end.view.setUint16(10, files.length, true); end.view.setUint32(12, directorySize, true);
 end.view.setUint32(16, offset, true);
 return new Blob([...parts, ...directory, end.bytes], {type: 'application/zip'});
}

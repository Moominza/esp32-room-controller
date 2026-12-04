/* Frida agent for SIMULATOR-ONLY InField tracing.
 * Emits probe names, static code addresses and result codes. It never emits
 * buffers, strings, register dumps or heap pointers. The only text it reads is
 * UI text, to extract a three-digit-or-shorter "Error Code" number.
 */
'use strict';

const PREFERRED_BASE = 0x400000;
const EXE = 'InField.exe';
const DLL = 'ParadoxNetwork.dll';
const BLOCKED_PORTS = [10000, 10001, 10002];  // live adapter and gateway

const PROBES = [
  { name: 'dll.record_serializer', module: DLL, va: 0x627ABC,
    bytes: '558bec83c4ec5356578bd98955fc8bf0', entry: true, leave: true },
  { name: 'dll.record_dispatch', module: DLL, va: 0x627BF4,
    bytes: '558bec83c4ec535657894df88bda8945fc', entry: true, leave: true },
  { name: 'dll.record_upload_parser', module: DLL, va: 0x627DA0,
    bytes: '558bec83c4f05356578bf18bda8945fc', entry: true, leave: true },
  { name: 'dll.record_checksum_result', module: DLL, va: 0x627E10,
    bytes: '817e4801040082751b', field: 0x48 },
  // The upgrade driver's own steps and their result codes.
  { name: 'exe.upgrade_login', module: EXE, va: 0x9BC6E0,
    bytes: '558bec83c4f85356578bf08b46048b80',
    entry: true, leave: true, low8: true },
  { name: 'exe.upgrade_read', module: EXE, va: 0x9BCBCC,
    bytes: '558bec83c4f45356578bf98955fc8bf0',
    entry: true, leave: true, low8: true },
  { name: 'exe.upgrade_write', module: EXE, va: 0x9BCE28,
    bytes: '558bec83c4f0535657894df88955fc8b',
    entry: true, leave: true, low8: true },
  { name: 'exe.upgrade_close', module: EXE, va: 0x9BC9E0,
    bytes: '558bec83c4f85356578bf08b46048b80',
    entry: true, leave: true, low8: true },
  // InField's log call (an import thunk). Only the upgrade task's step lines
  // are read; every other message is ignored unread beyond its prefix.
  { name: 'exe.upgrade_step', module: EXE, va: 0x6EE4A8,
    bytes: 'ff25eceec8008bc0', entry: true,
    fields: c => ({ step: upgradeStep(c.ecx) }),
    only: f => f.step !== null },
  // Firmware file lookup: area type and version numbers in, file name out.
  { name: 'exe.fw_lookup', module: EXE, va: 0xA703E8,
    bytes: '558bec515356884dff8bd88b7508', entry: true,
    fields: c => ({ step: 'type=' + (c.edx.toUInt32() & 0xff) + ' args=' +
      [c.ecx.toUInt32() & 0xff].concat([0x18, 0x14, 0x10, 0x0c, 8].map(
        o => c.esp.add(o).readU8())).join(',') }) },
  { name: 'exe.fw_found', module: EXE, va: 0xA726D7,
    bytes: '83beb402000000',
    fields: c => ({ step: fileName(c.esi.add(0x2b4).readPointer()) }) },
  { name: 'exe.fw_sections', module: EXE, va: 0xA72FEF,
    bytes: '8b40203b45f0',
    fields: c => ({ value: c.eax.add(0x20).readS32() }) },
  // Why a part or area is or is not upgraded: indexes, counts and flags only.
  { name: 'exe.select_callback', module: EXE, va: 0xA72038,
    bytes: 'ff9620010000',
    fields: c => ({ step: codeLocation(c.esi.add(0x120).readPointer()) || 'outside' }) },
  { name: 'exe.part_choice', module: EXE, va: 0xA720F1,
    bytes: '88901c040000',
    fields: c => ({ index: c.ebx.toInt32(), value: c.edx.toUInt32() & 0xff }) },
  { name: 'exe.part_loop', module: EXE, va: 0xA73038,
    bytes: '3b58087d11',
    fields: c => ({ index: c.ebx.toInt32(), value: c.eax.add(8).readS32() }) },
  { name: 'exe.area_loop', module: EXE, va: 0xA73018,
    bytes: '8b40083b45f4',
    fields: c => ({ index: c.ebx.toInt32(), value: c.eax.add(8).readS32() }) },
  { name: 'exe.area_skip', module: EXE, va: 0xA7257D,
    bytes: '80781c000f85',
    fields: c => ({ index: c.ebp.sub(12).readS32(), value: c.eax.add(0x1c).readU8() }) },
  // Virtual methods of InField's IP connection class. Callers only, no data:
  // whoever calls these on the upgrade connection is the upgrade code.
  { name: 'exe.ip_open', module: EXE, va: 0x8762B4,
    bytes: '558bec6a006a0053568bf033c055686b', entry: true },
  { name: 'exe.ip_close', module: EXE, va: 0x8771CC,
    bytes: '558bec538bd8c7830801000007000000', entry: true },
  { name: 'exe.ip_call_876cd8', module: EXE, va: 0x876CD8,
    bytes: '558bec83c4dc5333d28955e08955dc89', entry: true },
  { name: 'exe.ip_call_8768fc', module: EXE, va: 0x8768FC,
    bytes: '558bec515356894dfc8bf08b5d0cc786', entry: true },
  { name: 'exe.ip_call_8769e8', module: EXE, va: 0x8769E8,
    bytes: '558bec83c4f8535657894dfc8bf28bd8', entry: true },
  { name: 'exe.ip_tx_raw', module: EXE, va: 0x876EC0,
    bytes: '558bec83c4f453568955fc8bf0b3038b', entry: true },
  { name: 'exe.ip_call_87da10', module: EXE, va: 0x87DA10,
    bytes: '558bec83c4f05356578bf833db66c745', entry: true },
  // Two serializers that build a 70 00 05 frame; shows whether either runs.
  { name: 'dll.terminate_70_a', module: DLL, va: 0x628D84,
    bytes: '558bec5153568bf18bd8b80200008185', entry: true, leave: true },
  { name: 'dll.terminate_70_b', module: DLL, va: 0x6E6270,
    bytes: '558bec83c4f853568bf18bd8b8020000', entry: true, leave: true },
  { name: 'exe.mg_send', module: EXE, va: 0xAE5D1C,
    bytes: '558bec83c4f053565733db', entry: true, frame: true },
  { name: 'exe.mg_validate', module: EXE, va: 0xAE7304,
    bytes: '558bec83c4f05356578bd9', entry: true, leave: true, low8: true,
    frame: true },
  { name: 'exe.tevo_record_result', module: EXE, va: 0xADF436,
    bytes: '8b45fce81a14feff' },
  // Result notifications that end in the "Error Code" dialogs.
  { name: 'exe.post_message', module: EXE, va: 0xAF13C4,
    bytes: '558bec5356578bf98bf28bd8', entry: true,
    fields: c => ({ message: c.edx.toUInt32(), code: c.ecx.toUInt32() }),
    only: f => f.message >= 0x5A0 && f.message <= 0x690 },
  { name: 'exe.report_result_a', module: EXE, va: 0xAF29B0,
    bytes: '558bec83c4f853568bf18bd8', entry: true,
    fields: c => ({ code: c.ecx.toUInt32() }) },
  { name: 'exe.report_result_b', module: EXE, va: 0xAF732C,
    bytes: '558bec515356578bf98bf28b', entry: true,
    fields: c => ({ code: c.edx.toUInt32() }) },
  { name: 'exe.upload_record_result', module: EXE, va: 0xAEB004,
    bytes: '558bec83c4f85356578bd985', entry: true, leave: true, low8: true,
    frame: true },
  { name: 'exe.not_responding_timer', module: EXE, va: 0xAE69D0,
    bytes: '558bec6a005356578bf033c0', entry: true },
  { name: 'exe.confirmation_timer', module: EXE, va: 0xAE683C,
    bytes: '558bec5356578bd833c05568', entry: true },
  // Winsock error number on its way to the communication-error dialog.
  { name: 'exe.socket_error', module: EXE, va: 0xAADF92,
    bytes: '8bd38b433cff5338', fields: c => ({ code: c.ecx.toUInt32() }) },
  { name: 'exe.ui_result', module: EXE, va: 0xBF4634,
    bytes: '558bec53568bf18bda', entry: true,
    fields: c => ({ code: c.ecx.add(4).readU32() }) },
];

const STEP_PREFIX = 'TProduct.Execute_TaskBegin';

function upgradeStep(pointer) {
  try {
    if (pointer.isNull()) return null;
    for (let i = 0; i < STEP_PREFIX.length; i++) {
      if (pointer.add(i * 2).readU16() !== STEP_PREFIX.charCodeAt(i)) return null;
    }
    return pointer.add(STEP_PREFIX.length * 2).readUtf16String()
      .replace(/^[ -]+/, '').replace(/[^ -~]/g, '?').slice(0, 64);
  } catch (e) { return null; }
}

// A firmware file name chosen by InField; '(none)' when it found nothing.
function fileName(pointer) {
  if (pointer.isNull()) return '(none)';
  return pointer.readUtf16String().replace(/[^ -~]/g, '?').slice(-64);
}

function hex(buffer) {
  return Array.from(new Uint8Array(buffer),
    b => ('0' + b.toString(16)).slice(-2)).join('');
}

// Translate a runtime address to "module!staticVA"; null outside InField code.
function codeLocation(address) {
  for (const name of [EXE, DLL]) {
    const m = Process.findModuleByName(name);
    if (m !== null && address.compare(m.base) >= 0 &&
        address.compare(m.base.add(m.size)) < 0) {
      const va = address.sub(m.base).toUInt32() + PREFERRED_BASE;
      return name + '!' + ('00000000' + va.toString(16)).slice(-8).toUpperCase();
    }
  }
  return null;
}

// Follow the saved-EBP chain; Delphi code normally keeps frame pointers.
function callers(context, atEntry) {
  const found = [];
  const add = a => { const l = codeLocation(a); if (l !== null) found.push(l); };
  try {
    if (atEntry) add(context.esp.readPointer());
    let frame = context.ebp;
    for (let i = 0; i < 40 && !frame.isNull(); i++) {
      add(frame.add(4).readPointer());
      const next = frame.readPointer();
      if (next.compare(frame) <= 0) break;
      frame = next;
    }
  } catch (e) { /* end of readable chain */ }
  return found.slice(0, 16);
}

let sequence = 0;
const counts = {};
function emit(event) {
  const key = event.probe + ':' + event.phase + ':' + event.opcode;
  counts[key] = (counts[key] || 0) + 1;
  if (counts[key] > 20000) return;  // above 30 minutes of 4/s polling
  event.sequence = ++sequence;
  event.thread = Process.getCurrentThreadId();
  event.ms = Date.now();
  send(event);
}

function installProbe(probe) {
  const address = Process.getModuleByName(probe.module)
    .base.add(probe.va - PREFERRED_BASE);
  const actual = hex(address.readByteArray(probe.bytes.length / 2));
  if (actual !== probe.bytes) {
    send({ status: 'probe_rejected', probe: probe.name, reason: 'code bytes differ' });
    return false;
  }
  const callbacks = {
    onEnter() {
      const event = { probe: probe.name, phase: probe.entry ? 'enter' : 'hit',
                      callers: callers(this.context, !!probe.entry) };
      try {
        if (probe.frame) {
          // Command byte and byte count only; the rest of the frame is unread.
          event.opcode = this.context.edx.readU8();
          event.length = this.context.ecx.toInt32() + 1;
        }
        if (probe.fields) {
          const fields = probe.fields(this.context);
          if (probe.only && !probe.only(fields)) return;
          Object.assign(event, fields);
        }
      } catch (e) { event.reason = 'control field unreadable'; }
      if (probe.field !== undefined) {
        // One fixed control field: the checksum routine's result code.
        event.result = this.context.esi.add(probe.field).readU32();
      }
      emit(event);
    }
  };
  if (probe.leave) {
    callbacks.onLeave = function (retval) {
      const value = retval.toUInt32();
      emit({ probe: probe.name, phase: 'leave',
             result: probe.low8 ? value & 0xff : value });
    };
  }
  // Frida needs a plain onEnter function for mid-instruction probes.
  Interceptor.attach(address, probe.leave || probe.entry ?
    callbacks : callbacks.onEnter);
  return true;
}

function reportErrorText(api, text, context) {
  if (text === null) return;
  const match = /error\s*code\s*:?\s*(\d{1,3})(?!\d)/i.exec(text);
  if (match === null) return;
  const key = 'ui:' + match[1];
  const now = Date.now();
  if (now - (reportErrorText.last[key] || 0) < 5000) return;  // repaints
  reportErrorText.last[key] = now;
  emit({ probe: 'ui.error_code', phase: api, result: Number(match[1]),
         callers: callers(context, true) });
}
reportErrorText.last = {};

function hookText(module, name, textArgument, lengthArgument, wide) {
  const target = Process.getModuleByName(module).findExportByName(name);
  if (target === null) return;
  Interceptor.attach(target, {
    onEnter(args) {
      const pointer = args[textArgument];
      if (pointer.isNull()) return;
      let length = lengthArgument === null ? -1 : args[lengthArgument].toInt32();
      if (length > 1000) return;
      try {
        const text = wide ? pointer.readUtf16String(length)
                          : (length < 0 ? pointer.readAnsiString()
                                        : pointer.readAnsiString(length));
        reportErrorText(name, text, this.context);
      } catch (e) { /* unreadable text is ignored */ }
    }
  });
}

// Socket activity: sizes, the cleartext IP header's type and command bytes,
// and which InField code asked. Payloads are never read.
function watchSockets() {
  const ws = Process.getModuleByName('ws2_32.dll');
  Interceptor.attach(ws.getExportByName('send'), {
    onEnter(args) {
      const event = { probe: 'net.send', phase: 'enter', length: args[2].toInt32(),
                      callers: callers(this.context, true) };
      try {
        if (event.length >= 16 && args[1].readU8() === 0xaa) {
          event.message = args[1].add(3).readU8();
          event.opcode = args[1].add(5).readU8();
        }
      } catch (e) { event.reason = 'control field unreadable'; }
      emit(event);
    }
  });
  Interceptor.attach(ws.getExportByName('recv'), {
    onLeave(retval) {
      emit({ probe: 'net.recv', phase: 'leave', length: retval.toInt32() });
    }
  });
  for (const name of ['shutdown', 'closesocket']) {
    Interceptor.attach(ws.getExportByName(name), {
      onEnter() {
        emit({ probe: 'net.' + name, phase: 'enter',
               callers: callers(this.context, true) });
      }
    });
  }
}

// Refuse any connection towards the live adapter or the gateway.
function guardConnections() {
  const ws = Process.getModuleByName('ws2_32.dll');
  for (const name of ['connect', 'WSAConnect']) {
    Interceptor.attach(ws.getExportByName(name), {
      onEnter(args) {
        const address = args[1];
        if (address.isNull() || address.readU16() !== 2) return;
        const port = (address.add(2).readU8() << 8) | address.add(3).readU8();
        const blocked = BLOCKED_PORTS.indexOf(port) !== -1;
        if (blocked) args[2] = ptr(0);  // invalid length makes the call fail
        emit({ probe: 'net.connect', phase: blocked ? 'blocked' : 'allowed',
               result: port });
      }
    });
  }
}

function install() {
  Process.getModuleByName('ws2_32.dll');
  guardConnections();
  watchSockets();
  const installed = PROBES.filter(installProbe).map(p => p.name);
  hookText('user32.dll', 'SetWindowTextW', 1, null, true);
  hookText('user32.dll', 'SetWindowTextA', 1, null, false);
  hookText('user32.dll', 'MessageBoxW', 1, null, true);
  hookText('user32.dll', 'MessageBoxA', 1, null, false);
  hookText('user32.dll', 'DrawTextW', 1, 2, true);
  hookText('user32.dll', 'DrawTextA', 1, 2, false);
  hookText('user32.dll', 'DrawTextExW', 1, 2, true);
  send({ status: 'ready', installed: installed, expected: PROBES.length });
}

rpc.exports = { install: install };

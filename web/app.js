'use strict';
// Room Controller dashboard. Polling with an overlap guard and tab navigation
// follow the Barista Controller. All text is written with textContent.

const COLORS = ['#338ced', '#e76624', '#00a888'];
const HISTORY_MS = 60000;
const TRAIL_LENGTH = 24;
const ZONES = 4;

let status = null;
let layout = null;
let config = null;
let currentTab = 'overview';
let selectedSensor = null;
let layoutDirty = false;
let history = [];
let trails = [[], [], []];
let lastEventsAt = 0;
let pointer = null;

const $ = (id) => document.getElementById(id);

function element(tag, text, className) {
  const node = document.createElement(tag);
  if (text !== undefined && text !== null) node.textContent = text;
  if (className) node.className = className;
  return node;
}

function setText(id, text, tone) {
  const node = $(id);
  node.textContent = text;
  node.classList.remove('tone-ok', 'tone-warn', 'tone-bad', 'tone-idle');
  if (tone) node.classList.add(tone);
}

function fillRows(id, rows) {
  const body = typeof id === 'string' ? $(id) : id;
  body.replaceChildren(...rows.map(([label, value, tone]) => {
    const row = element('tr');
    row.append(element('td', label), element('td', value, 'val ' + (tone || '')));
    return row;
  }));
}

const dash = (value, suffix) => (value === null || value === undefined) ? '--' : value + (suffix || '');

function presenceView(presence) {
  if (presence === 'occupied') return ['OCCUPIED', 'tone-warn'];
  if (presence === 'clear') return ['CLEAR', 'tone-ok'];
  return ['UNAVAILABLE', 'tone-bad'];
}

function commView(comm) {
  if (comm === 'online') return ['Online', 'tone-ok'];
  if (comm === 'offline') return ['Offline', 'tone-bad'];
  return ['No data received', 'tone-bad'];
}

function uptimeText(seconds) {
  const d = Math.floor(seconds / 86400);
  const h = Math.floor(seconds % 86400 / 3600);
  const m = Math.floor(seconds % 3600 / 60);
  const s = seconds % 60;
  return (d ? d + 'd ' : '') + h + 'h ' + m + 'm ' + s + 's';
}

const sensors = () => status ? status.sensors : [];
const trackingSensor = () => sensors().find((s) => s.capabilities.tracking);

// ---------------------------------------------------------------- navigation
function showTab(name) {
  if (!document.querySelector('.tabpage[data-tab="' + name + '"]')) name = 'overview';
  currentTab = name;
  document.querySelectorAll('.tabpage').forEach((p) => p.classList.toggle('active', p.dataset.tab === name));
  document.querySelectorAll('.tab').forEach((t) => t.classList.toggle('active', t.dataset.tab === name));
  if (location.hash.slice(1) !== name) window.history.replaceState(null, '', '#' + name);
  // Keep the selected tab visible when the tab bar scrolls sideways.
  const bar = document.querySelector('.tabs');
  const active = bar.querySelector('.tab.active');
  bar.scrollLeft = active.offsetLeft - bar.offsetLeft - (bar.clientWidth - active.offsetWidth) / 2;
  lastEventsAt = 0;
  render();
}

// ---------------------------------------------------------------- plan view
function toRoom(plan, x, y) {
  const a = plan.heading * Math.PI / 180;
  const c = Math.cos(a), s = Math.sin(a);
  const lateral = plan.mirrorX ? -x : x;
  return { x: plan.sensorX + c * lateral - s * y, y: plan.sensorY + s * lateral + c * y };
}

function prepareCanvas(canvas) {
  const rect = canvas.getBoundingClientRect();
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const w = Math.round(rect.width), h = Math.round(rect.height);
  if (w < 10 || h < 10) return null;
  if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
    canvas.width = Math.round(w * dpr);
    canvas.height = Math.round(h * dpr);
  }
  const ctx = canvas.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);
  ctx.font = '12px Arial';
  ctx.textAlign = 'left';
  ctx.textBaseline = 'alphabetic';
  ctx.lineWidth = 1;
  ctx.setLineDash([]);
  return { ctx, w, h };
}

function drawPlan(canvas, plan, sensor, withTrails) {
  const prepared = prepareCanvas(canvas);
  if (!prepared || !plan || !(plan.width > 0) || !(plan.depth > 0)) return;
  const { ctx, w, h } = prepared;
  const margin = 28;
  const scale = Math.min((w - 2 * margin) / plan.width, (h - 2 * margin) / plan.depth);
  const left = (w - plan.width * scale) / 2;
  const top = (h - plan.depth * scale) / 2;
  const px = (x) => left + x * scale;
  const py = (y) => top + y * scale;

  // 1 m grid and room outline
  ctx.strokeStyle = '#1d2630';
  ctx.fillStyle = '#91a1b2';
  ctx.beginPath();
  for (let x = 0; x <= plan.width; x += 1000) { ctx.moveTo(px(x), py(0)); ctx.lineTo(px(x), py(plan.depth)); }
  for (let y = 0; y <= plan.depth; y += 1000) { ctx.moveTo(px(0), py(y)); ctx.lineTo(px(plan.width), py(y)); }
  ctx.stroke();
  ctx.strokeStyle = '#5b6b7c';
  ctx.lineWidth = 2;
  ctx.strokeRect(px(0), py(0), plan.width * scale, plan.depth * scale);
  ctx.lineWidth = 1;
  ctx.fillText((plan.width / 1000).toFixed(2) + ' m', px(0), py(0) - 8);
  ctx.save();
  ctx.translate(px(0) - 8, py(plan.depth));
  ctx.rotate(-Math.PI / 2);
  ctx.fillText((plan.depth / 1000).toFixed(2) + ' m', 0, 0);
  ctx.restore();

  // Zones
  const zoneState = {};
  if (sensor && sensor.tracking) sensor.tracking.zones.forEach((z) => { zoneState[z.index] = z.presence; });
  const targets = sensor && sensor.tracking && sensor.tracking.targets ? sensor.tracking.targets : [];
  const points = targets.map((t) => Object.assign({ t }, toRoom(plan, t.x, t.y)));
  plan.zones.forEach((zone, i) => {
    if (!zone.enabled || !(zone.width > 0) || !(zone.depth > 0)) return;
    const occupied = withTrails
      ? zoneState[i] === 'occupied'
      : points.some((p) => p.x >= zone.x && p.x <= zone.x + zone.width && p.y >= zone.y && p.y <= zone.y + zone.depth);
    ctx.fillStyle = occupied ? 'rgba(201,134,74,.34)' : 'rgba(201,134,74,.08)';
    ctx.fillRect(px(zone.x), py(zone.y), zone.width * scale, zone.depth * scale);
    ctx.strokeStyle = '#c9864a';
    ctx.lineWidth = occupied ? 2 : 1;
    ctx.strokeRect(px(zone.x), py(zone.y), zone.width * scale, zone.depth * scale);
    ctx.fillStyle = '#e7eef5';
    ctx.fillText((zone.name || 'Zone ' + (i + 1)) + (occupied ? ' (occupied)' : ''), px(zone.x) + 5, py(zone.y) + 15, Math.max(20, zone.width * scale - 8));
  });

  // Sensor and its nominal field of view (+/-60 degrees, 6 m)
  const origin = toRoom(plan, 0, 0);
  ctx.save();
  ctx.beginPath();
  ctx.rect(px(0), py(0), plan.width * scale, plan.depth * scale);
  ctx.clip();
  ctx.beginPath();
  ctx.moveTo(px(origin.x), py(origin.y));
  const facing = (plan.heading + 90) * Math.PI / 180;
  ctx.arc(px(origin.x), py(origin.y), 6000 * scale, facing - Math.PI / 3, facing + Math.PI / 3);
  ctx.closePath();
  ctx.fillStyle = 'rgba(255,255,255,.035)';
  ctx.fill();
  ctx.strokeStyle = '#3b4756';
  ctx.setLineDash([4, 4]);
  ctx.stroke();
  ctx.restore();
  ctx.fillStyle = '#d9a36d';
  ctx.beginPath();
  const tip = toRoom(plan, 0, 14 / scale);
  const wingA = toRoom(plan, -9 / scale, -3 / scale);
  const wingB = toRoom(plan, 9 / scale, -3 / scale);
  ctx.moveTo(px(tip.x), py(tip.y));
  ctx.lineTo(px(wingA.x), py(wingA.y));
  ctx.lineTo(px(wingB.x), py(wingB.y));
  ctx.closePath();
  ctx.fill();

  // Targets
  if (withTrails) {
    trails.forEach((trail, i) => {
      trail.forEach((sample, n) => {
        const p = toRoom(plan, sample.x, sample.y);
        ctx.globalAlpha = 0.12 + 0.4 * n / TRAIL_LENGTH;
        ctx.fillStyle = COLORS[i];
        ctx.beginPath(); ctx.arc(px(p.x), py(p.y), 2.5, 0, 2 * Math.PI); ctx.fill();
      });
    });
    ctx.globalAlpha = 1;
  }
  let hover = null;
  points.forEach((p) => {
    const color = COLORS[p.t.id - 1];
    const inside = p.x >= 0 && p.x <= plan.width && p.y >= 0 && p.y <= plan.depth;
    const x = Math.max(8, Math.min(w - 8, px(p.x)));
    const y = Math.max(8, Math.min(h - 8, py(p.y)));
    ctx.beginPath(); ctx.arc(x, y, 8, 0, 2 * Math.PI);
    ctx.fillStyle = color; ctx.strokeStyle = '#0b1015'; ctx.lineWidth = 2;
    if (inside) { ctx.fill(); ctx.stroke(); } else { ctx.strokeStyle = color; ctx.stroke(); }
    ctx.fillStyle = '#fff';
    ctx.fillText('T' + p.t.id, x + 11, y + 4);
    if (pointer && pointer.canvas === canvas && Math.hypot(pointer.x - x, pointer.y - y) < 18) hover = { p, x, y };
  });
  if (hover) {
    const t = hover.p.t;
    drawTooltip(ctx, w, hover.x, hover.y, ['Target ' + t.id, 'x ' + t.x + ' mm, y ' + t.y + ' mm', 'distance ' + t.distance + ' mm', 'speed ' + t.speed + ' cm/s']);
  }
  if (!sensor || sensor.comm !== 'online') {
    ctx.fillStyle = 'rgba(11,16,21,.75)';
    ctx.fillRect(0, h / 2 - 22, w, 44);
    ctx.fillStyle = '#ff8a96';
    ctx.font = 'bold 16px Arial';
    ctx.textAlign = 'center';
    ctx.fillText('Sensor unavailable', w / 2, h / 2 + 6);
  }
}

function drawTooltip(ctx, width, x, y, lines) {
  const boxW = 180, boxH = 12 + lines.length * 15;
  const bx = Math.max(4, Math.min(x + 12, width - boxW - 4));
  const by = Math.max(4, y - boxH - 10);
  ctx.fillStyle = 'rgba(0,0,0,.85)';
  ctx.fillRect(bx, by, boxW, boxH);
  ctx.fillStyle = '#fff';
  lines.forEach((line, i) => ctx.fillText(line, bx + 7, by + 18 + i * 15, boxW - 14));
}

// ---------------------------------------------------------------- charts
// One measure per chart; gaps where the sensor was unavailable.
function drawHistory(canvas, title, key, unit, minTop) {
  const prepared = prepareCanvas(canvas);
  if (!prepared) return;
  const { ctx, w, h } = prepared;
  const now = Date.now();
  const top = Math.max(minTop, ...history.map((s) => s[key] || 0));
  const x = (time) => 6 + (w - 12) * (1 - (now - time) / HISTORY_MS);
  const y = (value) => h - 8 - (h - 34) * value / top;
  ctx.strokeStyle = '#222c37';
  ctx.beginPath();
  [0, 0.5, 1].forEach((f) => { ctx.moveTo(0, y(top * f)); ctx.lineTo(w, y(top * f)); });
  ctx.stroke();
  ctx.fillStyle = '#91a1b2';
  ctx.fillText(title, 8, 15);
  ctx.textAlign = 'right';
  ctx.fillText(Math.round(top) + unit, w - 8, 15);
  ctx.textAlign = 'left';
  ctx.strokeStyle = '#338ced';
  ctx.lineWidth = 2;
  ctx.beginPath();
  let drawing = false;
  history.forEach((sample) => {
    if (sample[key] === null) { drawing = false; return; }
    if (drawing) ctx.lineTo(x(sample.time), y(sample[key]));
    else ctx.moveTo(x(sample.time), y(sample[key]));
    drawing = true;
  });
  ctx.stroke();
  if (pointer && pointer.canvas === canvas && history.length) {
    const at = history.reduce((a, b) => Math.abs(x(a.time) - pointer.x) < Math.abs(x(b.time) - pointer.x) ? a : b);
    ctx.strokeStyle = '#fff'; ctx.lineWidth = 1;
    ctx.beginPath(); ctx.moveTo(x(at.time), 20); ctx.lineTo(x(at.time), h); ctx.stroke();
    drawTooltip(ctx, w, x(at.time), h, [((now - at.time) / 1000).toFixed(0) + ' s ago', title + ': ' + (at[key] === null ? 'unavailable' : at[key] + unit)]);
  }
}

function drawGates(canvas, gates) {
  const prepared = prepareCanvas(canvas);
  if (!prepared) return;
  const { ctx, w, h } = prepared;
  const m = gates && gates.measurement;
  const set = gates && gates.settings;
  const slot = (w - 12) / 9;
  const base = h - 20;
  const height = (value) => (base - 8) * Math.min(100, value) / 100;
  ctx.textAlign = 'center';
  for (let g = 0; g < 9; g++) {
    const x0 = 6 + g * slot;
    const bar = Math.max(4, slot / 2 - 5);
    [['movingGates', 'movingSensitivity', 0], ['stationaryGates', 'stationarySensitivity', 1]].forEach(([energy, threshold, n]) => {
      const x = x0 + 4 + n * (bar + 2);
      if (m && m[energy] && g < m[energy].length) {
        ctx.fillStyle = COLORS[n];
        ctx.fillRect(x, base - height(m[energy][g]), bar, height(m[energy][g]));
      }
      if (set && g < set[threshold].length) {
        ctx.fillStyle = '#fff';
        ctx.fillRect(x - 1, base - height(set[threshold][g]) - 1, bar + 2, 2);
      }
    });
    ctx.fillStyle = '#91a1b2';
    ctx.fillText('G' + g, x0 + slot / 2, h - 6);
  }
}

// ---------------------------------------------------------------- pages
function sensorCard(sensor, onClick) {
  const card = element('div', null, 'card sensor-card' + (sensor.id === selectedSensor ? ' selected' : ''));
  card.tabIndex = 0;
  const [presence, tone] = presenceView(sensor.presence);
  card.append(element('h2', sensor.name), element('div', sensor.room + ' · ' + sensor.model + ' · ' + sensor.transport, 'muted'), element('div', presence, 'value-large ' + tone));
  const table = element('table');
  const body = element('tbody');
  table.append(body);
  const rows = [['Communication', ...commView(sensor.comm)],
    ['Last update', sensor.lastUpdateAgeMs === null ? 'never' : (sensor.lastUpdateAgeMs / 1000).toFixed(1) + ' s ago']];
  if (sensor.tracking) {
    rows.push(['Targets', dash(sensor.tracking.targetCount)]);
    sensor.tracking.zones.forEach((z) => rows.push(['Zone: ' + z.name, ...presenceView(z.presence)]));
  }
  fillRows(body, rows);
  card.append(table);
  card.onclick = onClick;
  card.onkeydown = (e) => { if (e.key === 'Enter') onClick(); };
  return card;
}

function renderCards(id, onSelect) {
  $(id).replaceChildren(...sensors().map((s) => sensorCard(s, () => onSelect(s))));
}

function renderOverview() {
  renderCards('overviewCards', (s) => {
    selectedSensor = s.id;
    showTab(s.capabilities.tracking ? 'live' : 'sensors');
  });
}

function renderLive() {
  const sensor = trackingSensor();
  $('noTracking').classList.toggle('hidden', !status || !!sensor);
  $('liveContent').classList.toggle('hidden', !!status && !sensor);
  const targets = sensor && sensor.tracking.targets;
  $('liveTitle').textContent = sensor ? sensor.name + ' · ' + sensor.room : 'Room view';
  setText('liveCount', targets ? targets.length + (targets.length === 1 ? ' target' : ' targets') : 'UNAVAILABLE', targets ? null : 'tone-bad');
  $('targetRows').replaceChildren(...(targets || []).map((t) => {
    const row = element('tr');
    const id = element('td');
    id.append(element('span', null, 'swatch t' + t.id), document.createTextNode('T' + t.id));
    row.append(id, ...[t.x, t.y, t.distance, t.speed].map((v) => element('td', v, 'num')));
    return row;
  }));
  const zones = sensor ? sensor.tracking.zones : [];
  fillRows('liveZones', zones.length ? zones.map((z) => [z.name, ...presenceView(z.presence)]) : [['No zones enabled', '']]);
  drawPlan($('planCanvas'), layout, sensor, true);
  drawHistory($('countChart'), 'Target count', 'count', '', 3);
  drawHistory($('distanceChart'), 'Nearest target', 'distance', ' mm', 1000);
}

function renderSensors() {
  const list = sensors();
  if (!list.some((s) => s.id === selectedSensor)) selectedSensor = list.length ? list[0].id : null;
  renderCards('sensorCards', (s) => { selectedSensor = s.id; render(); });
  const sensor = list.find((s) => s.id === selectedSensor);
  $('sensorDetail').classList.toggle('hidden', !sensor);
  if (!sensor) return;
  $('detailTitle').textContent = sensor.name + ' details';
  const rows = [['Identifier', sensor.id], ['Model', sensor.model], ['Transport', sensor.transport], ['Room', sensor.room],
    ['Communication', ...commView(sensor.comm)], ['Presence', ...presenceView(sensor.presence)], ['Sensor firmware', sensor.firmware || 'not read']];
  if (sensor.tracking) rows.push(['Tracking mode', sensor.tracking.mode || 'not read']);
  $('trackingDetail').classList.toggle('hidden', !sensor.capabilities.tracking);
  $('gateDetail').classList.toggle('hidden', !sensor.capabilities.distanceGates);
  if (sensor.gates) {
    const m = sensor.gates.measurement, set = sensor.gates.settings;
    rows.push(['Moving target', m ? m.movingDistance + ' cm, energy ' + m.movingEnergy : '--'],
      ['Stationary target', m ? m.stationaryDistance + ' cm, energy ' + m.stationaryEnergy : '--'],
      ['Detection distance', m ? m.detectionDistance + ' cm' : '--'],
      ['OUT pin', sensor.outPin === undefined ? '--' : (sensor.outPin ? 'HIGH' : 'LOW')],
      ['Max gates (moving / still)', set ? set.maxMovingGate + ' / ' + set.maxStationaryGate : 'not read'],
      ['Presence timeout', set ? set.timeout + ' s' : 'not read'],
      ['Gate width', set && set.gateCm ? set.gateCm + ' cm' : 'not read']);
    $('gateNote').textContent = m && !m.engineering ? 'Per-gate energy needs engineering mode (serial command ENGINEERING ON).' : '';
    drawGates($('gateChart'), sensor.gates);
    const cell = (list, g) => element('td', list && g < list.length ? list[g] : '--', 'num');
    $('gateRows').replaceChildren(...Array.from({ length: 9 }, (_, g) => {
      const row = element('tr');
      row.append(element('td', 'G' + g), cell(m && m.movingGates, g), cell(set && set.movingSensitivity, g), cell(m && m.stationaryGates, g), cell(set && set.stationarySensitivity, g));
      return row;
    }));
  }
  fillRows('detailRows', rows);
}

function renderCalibration() {
  const sensor = trackingSensor();
  $('noCalibration').classList.toggle('hidden', !status || !!sensor);
  $('calibrationContent').classList.toggle('hidden', !!status && !sensor);
  const draft = layoutDirty ? readLayoutForm() : layout;
  drawPlan($('previewCanvas'), draft, sensor, false);
}

function renderNetwork() {
  if (!status) { fillRows('networkRows', [['State', 'UNAVAILABLE', 'tone-bad']]); return; }
  const n = status.network;
  const rows = [['State', n.mode, n.connected ? 'tone-ok' : 'tone-warn'], ['Network', n.ssid || '--'], ['IP address', n.ip || '--'],
    ['Local name', n.hostname ? n.hostname + '.local' : '--'], ['Signal', dash(n.rssi, ' dBm')], ['Reconnects', n.reconnects]];
  if (n.apOpen) rows.push(['Setup network', n.apSsid], ['Setup address', n.apIp], ['Setup clients', n.apClients]);
  fillRows('networkRows', rows);
}

function renderDiagnostics() {
  if (!status) { fillRows('systemRows', [['State', 'UNAVAILABLE', 'tone-bad']]); $('commDiagnostics').replaceChildren(); return; }
  const d = status.device, n = status.network;
  fillRows('systemRows', [['Firmware', d.version], ['Uptime', uptimeText(d.uptimeS)], ['Free memory', d.freeHeap.toLocaleString() + ' bytes'],
    ['Lowest free memory', d.minFreeHeap.toLocaleString() + ' bytes'], ['Restart reason', d.resetReason], ['Wi-Fi signal', dash(n.rssi, ' dBm')],
    ['MQTT', 'not included in this version', 'tone-idle']]);
  $('commDiagnostics').replaceChildren(...status.sensors.map((s) => {
    const box = element('div');
    const table = element('table');
    const body = element('tbody');
    table.append(body);
    fillRows(body, [['Status', ...commView(s.comm)], ['Sensor firmware', s.firmware || 'not read'],
      ['Last frame', s.lastUpdateAgeMs === null ? 'never' : s.lastUpdateAgeMs + ' ms ago'], ['Bytes received', s.stats.bytes.toLocaleString()],
      ['Valid data frames', s.stats.validFrames.toLocaleString()], ['Invalid frames', s.stats.invalidFrames.toLocaleString()],
      ['Command replies', s.stats.ackFrames.toLocaleString()]]);
    box.append(element('h3', s.name + ' (' + s.model + ', ' + s.transport + ')'), table);
    return box;
  }));
}

function renderHeader() {
  $('lostBanner').classList.toggle('active', !status);
  $('setupBanner').classList.toggle('active', !!status && status.network.apOpen && !status.network.connected);
  if (!status) {
    setText('topPresence', 'UNAVAILABLE', 'tone-bad');
    setText('topSensors', '--');
    setText('topWifi', '--');
    setText('topUptime', '--');
    return;
  }
  const list = status.sensors;
  const online = list.filter((s) => s.comm === 'online').length;
  // Occupied wins; "clear" only when every sensor can be heard.
  const overall = list.some((s) => s.presence === 'occupied') ? 'occupied'
    : (list.length && online === list.length ? 'clear' : 'unavailable');
  setText('topPresence', ...presenceView(overall));
  setText('topSensors', online + ' / ' + list.length, online === list.length ? 'tone-ok' : 'tone-bad');
  setText('topWifi', status.network.connected ? status.network.rssi + ' dBm' : status.network.mode, status.network.connected ? 'tone-ok' : 'tone-warn');
  setText('topUptime', uptimeText(status.device.uptimeS));
  $('firmwareLine').textContent = 'Firmware ' + status.device.version;
  $('deviceLine').textContent = status.device.name;
}

function render() {
  renderHeader();
  const pages = { overview: renderOverview, live: renderLive, sensors: renderSensors, calibration: renderCalibration, network: renderNetwork, diagnostics: renderDiagnostics };
  pages[currentTab]();
}

// ---------------------------------------------------------------- data
async function getJson(url) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 4000);
  try {
    const response = await fetch(url, { cache: 'no-store', signal: controller.signal });
    if (!response.ok) throw new Error('HTTP ' + response.status);
    return await response.json();
  } finally {
    clearTimeout(timer);
  }
}

function record(sensor) {
  const targets = sensor && sensor.tracking ? sensor.tracking.targets : null;
  const now = Date.now();
  history.push({ time: now, count: targets ? targets.length : null, distance: targets && targets.length ? Math.min(...targets.map((t) => t.distance)) : null });
  history = history.filter((s) => now - s.time <= HISTORY_MS);
  trails.forEach((trail, i) => {
    const t = targets && targets.find((item) => item.id === i + 1);
    if (t) trail.push({ x: t.x, y: t.y }); else trail.shift();
    if (trail.length > TRAIL_LENGTH) trail.shift();
  });
}

async function poll() {
  // The next request is scheduled only after this one ends, so they never overlap.
  try {
    status = await getJson('/api/status');
    if (!layout || layout.revision !== status.layoutRevision) {
      layout = await getJson('/api/layout');
      if (!layoutDirty) writeLayoutForm(layout);
    }
    record(trackingSensor());
    if (currentTab === 'diagnostics' && Date.now() - lastEventsAt > 3000) {
      lastEventsAt = Date.now();
      const events = (await getJson('/api/events')).events.reverse();
      $('eventRows').replaceChildren(...events.map((e) => {
        const row = element('tr');
        row.append(element('td', uptimeText(e.uptimeS)), element('td', e.text));
        return row;
      }));
    }
  } catch (error) {
    status = null;
    record(null);
  }
  try { render(); } catch (error) { console.error(error); }
  const fast = currentTab === 'live' || currentTab === 'calibration';
  setTimeout(poll, document.hidden ? 3000 : (fast ? 250 : 1000));
}

// ---------------------------------------------------------------- settings
function message(form, text, ok) {
  const node = form.querySelector('.message');
  node.textContent = text;
  node.className = 'message ' + (ok ? 'tone-ok' : 'tone-bad');
}

async function post(url, body, type) {
  const headers = { 'X-Room-Request': '1' };
  if (type) headers['Content-Type'] = type;
  const response = await fetch(url, { method: 'POST', headers, body });
  let result = null;
  try { result = await response.json(); } catch (error) { /* non-JSON reply */ }
  if (!response.ok) throw new Error(response.status === 401 ? 'Sign-in required' : (result && result.message) || 'HTTP ' + response.status);
  return result;
}

async function send(form, url, body, type) {
  message(form, 'Sending...', true);
  try {
    const result = await post(url, body, type);
    message(form, result.message, true);
    return true;
  } catch (error) {
    message(form, error.message, false);
    return false;
  }
}

function fillConfigForms() {
  const sensorForm = $('sensorForm').elements;
  sensorForm.sensorName.value = config.sensorName;
  sensorForm.roomName.value = config.roomName;
  sensorForm.model.value = config.model;
  $('deviceForm').elements.deviceName.value = config.deviceName;
  const wifi = $('wifiForm').elements;
  wifi.ssid.value = config.wifi.ssid;
  wifi.bssid.value = config.wifi.bssid;
  wifi.channel.value = config.wifi.channel;
  wifi.useBssid.checked = config.wifi.useBssid;
}

async function signIn() {
  try {
    const response = await fetch('/api/config', { cache: 'no-store' });
    if (!response.ok) throw new Error('refused');
    config = await response.json();
  } catch (error) {
    alert('Sign-in failed. User name: admin. Password: the setup key (serial command KEY).');
    return;
  }
  fillConfigForms();
  document.querySelectorAll('.protected').forEach((f) => { f.disabled = false; });
  document.querySelectorAll('.auth-note').forEach((n) => n.classList.add('hidden'));
}

async function saveDeviceSettings(form) {
  const body = new URLSearchParams({
    deviceName: $('deviceForm').elements.deviceName.value,
    sensorName: $('sensorForm').elements.sensorName.value,
    roomName: $('sensorForm').elements.roomName.value,
    model: $('sensorForm').elements.model.value
  });
  await send(form, '/api/settings', body);
}

function buildZoneEditors() {
  $('zoneEditors').replaceChildren(...Array.from({ length: ZONES }, (_, i) => {
    const box = element('div', null, 'zone');
    const enable = element('label', null, 'check');
    const check = element('input');
    check.type = 'checkbox';
    check.name = 'zone' + i + 'enabled';
    enable.append(check, document.createTextNode('Zone ' + (i + 1)));
    const name = element('label', 'Name');
    const nameInput = element('input');
    nameInput.name = 'zone' + i + 'name';
    nameInput.maxLength = 24;
    name.append(nameInput);
    const fields = element('div', null, 'fields');
    [['x', 'From left'], ['y', 'From top'], ['width', 'Width'], ['depth', 'Depth']].forEach(([key, text]) => {
      const label = element('label', text);
      const input = element('input');
      input.type = 'number';
      input.step = '0.01';
      input.min = '0';
      input.max = '20';
      input.name = 'zone' + i + key;
      label.append(input);
      fields.append(label);
    });
    box.append(enable, name, fields);
    return box;
  }));
}

const metres = (mm) => (mm / 1000).toFixed(2);
const millimetres = (input) => Math.round((parseFloat(input.value) || 0) * 1000);

function writeLayoutForm(source) {
  const f = $('layoutForm').elements;
  ['width', 'depth', 'sensorX', 'sensorY'].forEach((k) => { f[k].value = metres(source[k]); });
  f.heading.value = source.heading;
  f.wall.value = [0, 90, 180, 270].includes(source.heading) ? String(source.heading) : '';
  f.mirrorX.checked = source.mirrorX;
  source.zones.forEach((zone, i) => {
    f['zone' + i + 'enabled'].checked = zone.enabled;
    f['zone' + i + 'name'].value = zone.name || 'Zone ' + (i + 1);
    const fresh = !zone.enabled && !zone.width;
    f['zone' + i + 'x'].value = metres(zone.x);
    f['zone' + i + 'y'].value = metres(zone.y);
    f['zone' + i + 'width'].value = metres(fresh ? 1000 : zone.width);
    f['zone' + i + 'depth'].value = metres(fresh ? 1000 : zone.depth);
  });
}

function readLayoutForm() {
  const f = $('layoutForm').elements;
  return {
    width: millimetres(f.width), depth: millimetres(f.depth),
    sensorX: millimetres(f.sensorX), sensorY: millimetres(f.sensorY),
    heading: parseInt(f.heading.value, 10) || 0, mirrorX: f.mirrorX.checked,
    zones: Array.from({ length: ZONES }, (_, i) => ({
      enabled: f['zone' + i + 'enabled'].checked, name: f['zone' + i + 'name'].value.trim(),
      x: millimetres(f['zone' + i + 'x']), y: millimetres(f['zone' + i + 'y']),
      width: millimetres(f['zone' + i + 'width']), depth: millimetres(f['zone' + i + 'depth'])
    }))
  };
}

// Choosing a wall puts the sensor in the middle of it, facing into the room.
function placeOnWall() {
  const f = $('layoutForm').elements;
  if (f.wall.value === '') return;
  const heading = Number(f.wall.value);
  const width = parseFloat(f.width.value) || 0, depth = parseFloat(f.depth.value) || 0;
  const position = { 0: [width / 2, 0], 90: [width, depth / 2], 180: [width / 2, depth], 270: [0, depth / 2] }[heading];
  f.heading.value = heading;
  f.sensorX.value = position[0].toFixed(2);
  f.sensorY.value = position[1].toFixed(2);
}

async function scan() {
  const form = $('wifiForm');
  if (!await send(form, '/api/wifi/scan')) return;
  for (let attempt = 0; attempt < 15; attempt++) {
    await new Promise((resolve) => setTimeout(resolve, 1000));
    let result;
    try { result = await getJson('/api/wifi/scan'); } catch (error) { continue; }
    if (result.scanning) continue;
    const list = $('scanList');
    list.replaceChildren(new Option(result.networks.length + ' networks found: choose one', ''));
    result.networks.forEach((n) => {
      const option = new Option(n.ssid + ' | ' + n.rssi + ' dBm | ch ' + n.channel + (n.secure ? '' : ' | open'), n.ssid);
      option.dataset.bssid = n.bssid;
      option.dataset.channel = n.channel;
      option.dataset.secure = n.secure ? '1' : '';
      list.append(option);
    });
    message(form, result.networks.length ? 'Scan complete' : 'No networks found', result.networks.length > 0);
    return;
  }
  message(form, 'Scan did not finish', false);
}

function start() {
  document.querySelectorAll('.tab').forEach((t) => t.addEventListener('click', () => showTab(t.dataset.tab)));
  document.querySelectorAll('[data-goto]').forEach((b) => b.addEventListener('click', () => showTab(b.dataset.goto)));
  document.querySelectorAll('.signin').forEach((b) => b.addEventListener('click', signIn));
  buildZoneEditors();

  $('sensorForm').addEventListener('submit', (e) => { e.preventDefault(); saveDeviceSettings(e.target); });
  $('deviceForm').addEventListener('submit', (e) => { e.preventDefault(); saveDeviceSettings(e.target); });
  $('layoutForm').addEventListener('input', (e) => {
    layoutDirty = true;
    const f = $('layoutForm').elements;
    if (e.target.name === 'wall') placeOnWall();
    if (e.target.name === 'heading') f.wall.value = ['0', '90', '180', '270'].includes(f.heading.value) ? f.heading.value : '';
    render();
  });
  $('layoutForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    if (await send(e.target, '/api/layout', JSON.stringify(readLayoutForm()), 'application/json')) {
      layoutDirty = false;
      layout = null;
    }
  });
  $('layoutRevert').addEventListener('click', () => {
    layoutDirty = false;
    if (layout) writeLayoutForm(layout);
    message($('layoutForm'), 'Changes discarded', true);
    render();
  });
  $('updateForm').addEventListener('submit', (e) => {
    e.preventDefault();
    if (confirm('Install this firmware and restart the controller?')) send(e.target, '/api/update', new FormData(e.target));
  });
  $('scanButton').addEventListener('click', scan);
  $('scanList').addEventListener('change', (e) => {
    const option = e.target.selectedOptions[0];
    if (!option || !option.value) return;
    const f = $('wifiForm').elements;
    f.ssid.value = option.value;
    f.bssid.value = option.dataset.bssid;
    f.channel.value = option.dataset.channel;
    f.open.checked = !option.dataset.secure;
    f.password.value = '';
  });
  $('wifiForm').addEventListener('submit', (e) => {
    e.preventDefault();
    const f = e.target.elements;
    send(e.target, '/api/wifi/save', new URLSearchParams({
      ssid: f.ssid.value, password: f.password.value, open: f.open.checked ? '1' : '0',
      useBssid: f.useBssid.checked ? '1' : '0', bssid: f.bssid.value.trim(), channel: f.channel.value
    }));
  });
  $('forgetButton').addEventListener('click', () => {
    if (confirm('Remove the stored Wi-Fi network? The controller will restart into setup mode.')) send($('wifiForm'), '/api/wifi/forget');
  });
  $('restartButton').addEventListener('click', () => {
    if (confirm('Restart the controller now?')) send($('deviceForm'), '/api/restart');
  });

  ['planCanvas', 'countChart', 'distanceChart'].forEach((id) => {
    const canvas = $(id);
    const move = (e) => {
      const rect = canvas.getBoundingClientRect();
      pointer = { canvas, x: e.clientX - rect.left, y: e.clientY - rect.top };
      render();
    };
    canvas.addEventListener('pointermove', move);
    canvas.addEventListener('pointerdown', move);
    canvas.addEventListener('pointerleave', () => { pointer = null; render(); });
  });
  window.addEventListener('hashchange', () => showTab(location.hash.slice(1)));
  window.addEventListener('resize', render);
  showTab(location.hash.slice(1) || 'overview');
  poll();
}

start();

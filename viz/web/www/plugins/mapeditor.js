import { button, buttonRow, element, row, setLevel } from './util.js';

// 지도 편집기: 지도 목록에서 하나를 불러와 셀을 칠하고, 덮어쓰기(원본은 map.pgm.bak) 또는 새 이름으로 저장한다.
// map.pgm 그대로 다룬다 (0 = 장애물, 254 = 빈 곳, 205 = 모름). 파일은 로봇 쪽 map_catalog 가 가진다 (RPC map/image · map/image_put).
const PAINT = { occupied: 0, free: 254, unknown: 205 };
const UNDO_LIMIT = 30;
const CHUNK = 30000;  // 원본 바이트 (base64 로 40000자 < 서비스 문자열 한도 64KB)

function parsePgm(bytes) {
  let pos = 0;
  const token = () => {
    for (;;) {
      while (pos < bytes.length && /\s/.test(String.fromCharCode(bytes[pos]))) pos += 1;
      if (bytes[pos] !== 0x23) break;
      while (pos < bytes.length && bytes[pos] !== 0x0a) pos += 1;
    }
    let text = '';
    while (pos < bytes.length && !/\s/.test(String.fromCharCode(bytes[pos]))) text += String.fromCharCode(bytes[pos++]);
    return text;
  };
  if (token() !== 'P5') throw new Error('P5 pgm 이 아니다');
  const width = Number(token()), height = Number(token());
  token();  // maxval
  pos += 1;  // 헤더 끝 공백 한 칸
  return { width, height, header: bytes.slice(0, pos), data: bytes.slice(pos, pos + width * height) };
}

const toBytes = (b64) => Uint8Array.from(atob(b64), (c) => c.charCodeAt(0));
function toBase64(bytes) {
  let text = '';
  for (let i = 0; i < bytes.length; i += 0x8000) text += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(text);
}

export function init(host) {
  const view = host.addView({ id: 'mapeditor', title: 'Map Editor' });
  const body = host.addPanel('Map Editor');
  const status = row(body, 'status');
  setLevel(status, '지도를 고른다');

  const select = element('select');
  const field = element('div', 'field');
  field.append(element('label', '', 'map'), select);
  body.append(field);
  const tool = element('select');
  for (const [value, label] of [['occupied', '장애물 (검정)'], ['free', '빈 곳 (흰색)'], ['unknown', '모름 (회색)']]) {
    const option = element('option', '', label);
    option.value = value;
    tool.append(option);
  }
  const toolField = element('div', 'field');
  toolField.append(element('label', '', 'tool'), tool);
  body.append(toolField);
  const size = element('input');
  size.type = 'range'; size.min = 1; size.max = 15; size.value = 3;
  const sizeField = element('div', 'field');
  sizeField.append(element('label', '', 'brush'), size);
  body.append(sizeField);
  const buttons = buttonRow(body);

  const yamlBox = element('textarea');
  yamlBox.rows = 9; yamlBox.spellcheck = false;
  yamlBox.style.cssText = 'width:100%; font-family:monospace; margin-top:6px; box-sizing:border-box;';
  yamlBox.placeholder = 'map.yaml (resolution · origin · thresholds)';
  body.append(element('div', 'muted', 'map.yaml — 지도와 한 몸이라 같이 저장된다'), yamlBox);
  yamlBox.addEventListener('input', () => { dirty = true; });

  const canvas = element('canvas');
  canvas.style.cssText = 'image-rendering:pixelated; cursor:crosshair; touch-action:none; background:#888;';
  const wrap = element('div');
  wrap.style.cssText = 'overflow:auto; width:100%; height:100%;';
  wrap.append(canvas);
  view.panel.append(wrap);
  const context = canvas.getContext('2d');

  let current = null;  // { name, header, width, height, data, image }
  let undo = [];
  let zoom = 4;
  let dirty = false;

  const redraw = () => {
    if (!current) return;
    const image = context.createImageData(current.width, current.height);
    for (let i = 0; i < current.data.length; i += 1) {
      const v = current.data[i];
      image.data.set([v, v, v, 255], i * 4);
    }
    context.putImageData(image, 0, 0);
  };
  const fit = () => {
    if (!current) return;
    canvas.style.width = `${current.width * zoom}px`;
    canvas.style.height = `${current.height * zoom}px`;
  };

  async function open() {
    if (!select.value) return;
    if (dirty && !window.confirm('저장하지 않은 수정이 있다. 버리고 열까?')) return;
    try {
      // 서비스 문자열이 64KB 까지라 조각으로 받는다
      const name = select.value;
      let first = null, total = 0, parts = [];
      for (let got = 0; !first || got < total;) {
        const reply = await host.rpc('map/image', { name, offset: got, length: CHUNK });
        if (!reply.ok) throw new Error(reply.message || '응답 없음');
        first = first || reply; total = reply.total;
        const part = toBytes(reply.pgm);
        if (!part.length) throw new Error('지도가 중간에 끊겼다');
        parts.push(part); got += part.length;
      }
      const all = new Uint8Array(total);
      let at = 0;
      for (const part of parts) { all.set(part, at); at += part.length; }
      const pgm = parsePgm(all);
      current = { name: select.value, ...pgm };
      canvas.width = pgm.width; canvas.height = pgm.height;
      zoom = Math.max(1, Math.min(8, Math.floor(700 / Math.max(pgm.width, pgm.height))));
      yamlBox.value = first.yaml || '';
      undo = []; dirty = false;
      fit(); redraw();
      setLevel(status, `${current.name} ${pgm.width}×${pgm.height}`, 'ok');
    } catch (error) {
      setLevel(status, `열기 실패: ${error.message || error}`, 'bad');
    }
  }
  async function save(name, overwrite) {
    if (!current) { host.toast('지도를 먼저 연다'); return; }
    const bytes = new Uint8Array(current.header.length + current.data.length);
    bytes.set(current.header); bytes.set(current.data, current.header.length);
    setLevel(status, `저장 중 ${name} ...`, 'warn');
    try {
      let reply = { ok: false, message: '' };
      for (let at = 0; at < bytes.length; at += CHUNK) {
        reply = await host.rpc('map/image_put', { name, from: overwrite ? '' : current.name, offset: at, total: bytes.length, yaml: yamlBox.value,
                                                   pgm: toBase64(bytes.subarray(at, at + CHUNK)) });
        if (!reply.ok) break;
      }
      setLevel(status, reply.ok ? `${name}: ${reply.message}` : `저장 실패: ${reply.message}`, reply.ok ? 'ok' : 'bad');
      if (reply.ok) { dirty = false; if (!overwrite) { current.name = name; } }
    } catch (error) {
      setLevel(status, `저장 실패: ${error.message}`, 'bad');
    }
  }

  button(buttons, 'open', open);
  button(buttons, 'undo', () => {
    if (!current || !undo.length) return;
    current.data = undo.pop(); redraw();
  });
  button(buttons, 'zoom +', () => { zoom = Math.min(16, zoom + 1); fit(); });
  button(buttons, 'zoom −', () => { zoom = Math.max(1, zoom - 1); fit(); });
  button(buttons, 'save (덮어쓰기)', () => {
    if (current && window.confirm(`"${current.name}" 을(를) 덮어쓸까? (원본은 map.pgm.bak 에 남는다)`)) save(current.name, true);
  }, 'primary');
  button(buttons, 'save as…', () => {
    const name = current && window.prompt('새 지도 이름', `${current.name}_edit`);
    if (name) save(name.trim(), false);
  });

  // 드래그로 칠하기. 한 획이 undo 한 단계다.
  let painting = false, last = null;
  const paint = (event) => {
    const rect = canvas.getBoundingClientRect();
    const x = Math.floor((event.clientX - rect.left) / rect.width * current.width);
    const y = Math.floor((event.clientY - rect.top) / rect.height * current.height);
    const radius = Number(size.value) - 1, value = PAINT[tool.value];
    // 이전 점과 이어 칠한다 (빠르게 끌어도 끊기지 않게)
    const [x0, y0] = last || [x, y];
    const steps = Math.max(Math.abs(x - x0), Math.abs(y - y0), 1);
    for (let s = 0; s <= steps; s += 1) {
      const cx = Math.round(x0 + (x - x0) * s / steps), cy = Math.round(y0 + (y - y0) * s / steps);
      for (let dy = -radius; dy <= radius; dy += 1) {
        for (let dx = -radius; dx <= radius; dx += 1) {
          const px = cx + dx, py = cy + dy;
          if (dx * dx + dy * dy <= radius * radius + radius && px >= 0 && py >= 0 && px < current.width && py < current.height) {
            current.data[py * current.width + px] = value;
          }
        }
      }
    }
    last = [x, y]; dirty = true; redraw();
  };
  canvas.addEventListener('pointerdown', (event) => {
    if (!current) return;
    undo.push(current.data.slice()); if (undo.length > UNDO_LIMIT) undo.shift();
    painting = true; last = null; canvas.setPointerCapture(event.pointerId); paint(event);
  });
  canvas.addEventListener('pointermove', (event) => { if (painting) paint(event); });
  canvas.addEventListener('pointerup', () => { painting = false; });

  host.onTopic('map_list', (message) => {
    const keep = select.value;
    select.replaceChildren();
    for (const name of String(message.data || '').split('\n').filter(Boolean)) {
      const option = element('option', '', name);
      option.value = name;
      select.append(option);
    }
    if (keep) select.value = keep;
  });
}

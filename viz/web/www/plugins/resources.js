import { element } from './util.js';

// 장비 자원(ResourceMonitor 노드): diagnostics 의 "Resources" 항목 — CPU · 코어별 · RAM · swap · GPU · 온도 · 이 프로세스 · 최근 2분 그래프
const HISTORY = 120;  // 1 Hz 기준 2분

const STYLE = `
.res-row[hidden], .res-cores[hidden] { display:none; }  /* display:flex 가 hidden 속성을 덮지 않게 */
.res-head { display:flex; justify-content:space-between; gap:8px; font-size:12px; margin-bottom:6px; }
.res-row { display:flex; align-items:center; gap:8px; margin:4px 0; font-size:12px; }
.res-row .label { width:52px; color:#8e9bb0; flex:none; }
.res-bar { flex:1; height:8px; background:rgba(255,255,255,.08); border-radius:4px; overflow:hidden; }
.res-bar > i { display:block; height:100%; width:0; background:var(--accent); }
.res-bar > i.warn { background:var(--warn); }
.res-bar > i.bad { background:var(--bad); }
.res-val { width:104px; text-align:right; color:#cdd6e4; font-variant-numeric:tabular-nums; flex:none; }
.res-cores { display:flex; gap:3px; align-items:flex-end; height:28px; margin:2px 0 8px 60px; }
.res-cores i { flex:1; background:var(--accent); min-height:2px; border-radius:2px 2px 0 0; }
.res-cores i.warn { background:var(--warn); }
.res-cores i.bad { background:var(--bad); }
.res-spark { width:100%; height:44px; background:rgba(255,255,255,.04); border-radius:4px; margin-top:6px; }
.res-note { font-size:11px; color:#8e9bb0; margin-top:4px; }
`;

function installStyle() {
  if (document.getElementById('resources-plugin-style')) return;
  const style = document.createElement('style');
  style.id = 'resources-plugin-style';
  style.textContent = STYLE;
  document.head.append(style);
}

const levelClass = (percent) => (percent >= 90 ? 'bad' : percent >= 70 ? 'warn' : '');

function makeRow(parent, label) {
  const row = element('div', 'res-row');
  const bar = element('div', 'res-bar');
  const fill = document.createElement('i');
  bar.append(fill);
  const value = element('div', 'res-val', '-');
  row.append(element('div', 'label', label), bar, value);
  row.hidden = true;  // 값이 올 때만 보인다 (swap · GPU 는 없는 장비가 있다)
  parent.append(row);
  return {
    set(percent, text) {
      row.hidden = false;
      fill.style.width = `${Math.max(0, Math.min(100, percent))}%`;
      fill.className = levelClass(percent);
      value.textContent = text;
    },
    hide() { row.hidden = true; },
  };
}

export function init(host) {
  installStyle();
  const body = host.addPanel('Resources');
  const head = element('div', 'res-head');
  const title = element('div', 'name', '-');
  const state = element('div', 'muted', '대기');
  head.append(title, state);
  const cpu = makeRow(body, 'CPU');
  const cores = element('div', 'res-cores');
  cores.hidden = true;
  body.append(cores);
  const mem = makeRow(body, 'RAM');
  const swap = makeRow(body, 'Swap');
  const gpu = makeRow(body, 'GPU');
  const vram = makeRow(body, 'VRAM');
  const spark = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  spark.setAttribute('class', 'res-spark');
  spark.setAttribute('viewBox', `0 0 ${HISTORY} 100`);
  spark.setAttribute('preserveAspectRatio', 'none');
  const lineCpu = document.createElementNS('http://www.w3.org/2000/svg', 'polyline');
  const lineMem = document.createElementNS('http://www.w3.org/2000/svg', 'polyline');
  for (const [line, color] of [[lineCpu, 'var(--accent)'], [lineMem, 'var(--warn)']]) {
    line.setAttribute('fill', 'none');
    line.setAttribute('stroke', color);
    line.setAttribute('stroke-width', '1.5');
    line.setAttribute('vector-effect', 'non-scaling-stroke');
    spark.append(line);
  }
  const detail = element('div', 'res-note', '');
  const legend = element('div', 'res-note', 'CPU(초록) · RAM(노랑) 최근 2분');
  body.prepend(head);
  body.append(spark, legend, detail);

  const history = { cpu: [], mem: [] };
  let last = 0;

  const points = (values) => values.map((v, i) => `${HISTORY - values.length + i},${100 - Math.max(0, Math.min(100, v))}`).join(' ');
  const push = (list, value) => { list.push(value); if (list.length > HISTORY) list.shift(); };

  host.onTopic('diagnostics', (message) => {
    for (const status of (message.status || [])) {
      if (status.name !== 'Resources') continue;
      last = performance.now();
      const v = Object.fromEntries((status.values || []).map((e) => [e.key, e.value]));
      const num = (key) => (v[key] !== undefined ? Number(v[key]) : NaN);
      title.textContent = status.hardware_id || 'Resources';
      state.textContent = status.message || '-';
      state.style.color = status.level >= 2 ? 'var(--bad)' : status.level === 1 ? 'var(--warn)' : 'var(--accent)';

      if (!Number.isNaN(num('cpu_percent'))) {
        cpu.set(num('cpu_percent'), `${num('cpu_percent').toFixed(0)} %`);
        push(history.cpu, num('cpu_percent'));
      }
      const coreList = (v.cpu_cores_percent || '').split(',').filter(Boolean).map(Number);
      cores.hidden = coreList.length === 0;
      cores.replaceChildren(...coreList.map((p) => {
        const bar = document.createElement('i');
        bar.style.height = `${Math.max(2, p)}%`;
        bar.className = levelClass(p);
        bar.title = `${p.toFixed(0)} %`;
        return bar;
      }));
      if (!Number.isNaN(num('mem_percent'))) {
        mem.set(num('mem_percent'), `${num('mem_used_mb')} / ${num('mem_total_mb')} MB`);
        push(history.mem, num('mem_percent'));
      }
      if (!Number.isNaN(num('swap_total_mb')) && num('swap_total_mb') > 0) {
        swap.set(100 * num('swap_used_mb') / num('swap_total_mb'), `${num('swap_used_mb')} / ${num('swap_total_mb')} MB`);
      } else {
        swap.hide();
      }
      if (!Number.isNaN(num('gpu_percent'))) {
        gpu.set(num('gpu_percent'), `${num('gpu_percent').toFixed(0)} % · ${v.gpu_temperature_c || '-'}°C`);
        vram.set(100 * num('gpu_mem_used_mb') / num('gpu_mem_total_mb'), `${num('gpu_mem_used_mb')} / ${num('gpu_mem_total_mb')} MB`);
      } else {
        gpu.hide();
        vram.hide();
      }
      lineCpu.setAttribute('points', points(history.cpu));
      lineMem.setAttribute('points', points(history.mem));
      const parts = [];
      if (v.temperature_c) parts.push(`온도 ${v.temperature_c}°C`);
      if (v.process_cpu_percent) parts.push(`이 프로세스 CPU ${v.process_cpu_percent}% (코어 1개=100)`);
      if (v.process_rss_mb) parts.push(`RSS ${v.process_rss_mb} MB`);
      if (v.load_avg) parts.push(`load ${v.load_avg}`);
      if (v.gpu_name) parts.push(v.gpu_name);
      detail.textContent = parts.join(' · ');
    }
  });

  setInterval(() => {  // 메시지가 끊기면 알린다
    if (last && performance.now() - last > 4000) {
      state.textContent = '끊김';
      state.style.color = 'var(--bad)';
    }
  }, 1000);
}

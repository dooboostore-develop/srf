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
.res-cmds { display:flex; flex-wrap:wrap; gap:4px; margin-bottom:6px; }
.res-cmds button.danger { color:var(--bad); }
.res-term { height:320px; background:#000; border-radius:4px; overflow:hidden; }
.res-term[hidden] { display:none; }
`;

// 장비 명령 버튼: 웹 터미널에 쳐 준다. confirm 이 있으면 확인 창 뒤. oneShot 은 터미널이 아니라 system/command 로 (엔진의 자식 sh 라 $PPID = 엔진).
// 엔진 다시 켜기: 엔진 (pid $PPID) 의 명령줄 · 작업 폴더 · 표준 출력 파일 (pak: artifacts/logs/engine.log) 을 읽어 두고, 분리된 (setsid) 셸이 끄고 같은 것으로 다시 켠다
const RESTART_ENGINE = "setsid -f sh -c 'p=$1; c=$(mktemp) && cat /proc/$p/cmdline >$c || exit 1; d=$(readlink /proc/$p/cwd); "
  + "l=$(readlink /proc/$p/fd/1); case \"$l\" in /*) ;; *) l=/dev/null ;; esac; sleep 1; kill $p; "
  + "for i in $(seq 50); do kill -0 $p 2>/dev/null || break; sleep 0.2; done; kill -9 $p 2>/dev/null; "
  + "cd \"$d\" && exec <$c && rm -f $c && exec xargs -0 env >\"$l\" 2>&1' sh $PPID </dev/null >/dev/null 2>&1; "
  + "echo \"엔진 pid $PPID: 1 초 뒤 끄고 같은 명령 ($(tr '\\0' ' ' </proc/$PPID/cmdline)) 으로 다시 켭니다\"";
const PRESETS = [
  { title: '네트워크', cmd: 'ip -br addr' },
  { title: 'WiFi', cmd: 'nmcli -f IN-USE,SSID,SIGNAL,RATE dev wifi 2>/dev/null || iwconfig' },
  { title: '디스크', cmd: 'df -h' },
  { title: 'uptime', cmd: 'uptime' },
  { title: '엔진 다시 켜기', cmd: RESTART_ENGINE, oneShot: true, confirm: '엔진을 끄고 같은 명령으로 다시 켭니다. 몇 초 동안 연결이 끊깁니다.' },
  { title: '재부팅', cmd: 'sudo reboot', confirm: '로봇을 재부팅합니다 (터미널에 sudo 비밀번호).' },
  { title: '전원 끄기', cmd: 'sudo shutdown -h now', confirm: '로봇 전원을 끕니다 — 다시 켜려면 손으로. (터미널에 sudo 비밀번호)' },
];
const SAVED_KEY = 'srf.resources.commands';  // 직접 만든 버튼 [{title, cmd}]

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

  initTerminal(host);

  setInterval(() => {  // 메시지가 끊기면 알린다
    if (last && performance.now() - last > 4000) {
      state.textContent = '끊김';
      state.style.color = 'var(--bad)';
    }
  }, 1000);
}

// 웹 터미널 (resource_monitor 의 system/terminal/* · 토픽 system/terminal/out). [열기] 를 눌러야 로봇에 셸이 열린다
function initTerminal(host) {
  const body = host.addPanel('명령 · 터미널');
  const buttons = element('div', 'res-cmds');
  const box = element('div', 'res-term');
  box.hidden = true;
  const note = element('div', 'res-note', '버튼은 터미널에 명령을 쳐 준다 (sudo 는 비밀번호를 터미널에). 우클릭 = 만든 버튼 지우기. 10 분 입력이 없으면 닫힌다.');
  body.append(buttons, box, note);
  let term = null;
  let fit = null;
  let id = null;
  let opening = null;
  let queue = '';
  let flushTimer = 0;

  // 입력은 토픽으로 (응답을 기다리지 않는다): 서비스는 키마다 왕복 · 로봇의 RPC 줄 (다른 느린 서비스 뒤) 에 서서 느리고 5 s 에 끊겼다.
  // 같은 틱에 온 키는 모아 한 번에, 긴 붙여넣기는 4096 자씩 (선 위 문자열 65535 바이트 한계)
  const flush = () => {
    flushTimer = 0;
    if (id === null) { queue = ''; return; }
    for (let at = 0; at < queue.length; at += 4096) {
      host.sendString('system/terminal/in', JSON.stringify({ id, data: queue.slice(at, at + 4096) }));
    }
    queue = '';
  };
  const type = (data) => { queue += data; if (!flushTimer) flushTimer = setTimeout(flush, 0); };

  const open = async () => {
    if (id !== null) return true;
    if (opening) return opening;
    opening = (async () => {
      if (!term) {
        if (!document.getElementById('xterm-style')) {
          const link = document.createElement('link');
          link.id = 'xterm-style';
          link.rel = 'stylesheet';
          link.href = '/vendor/xterm/xterm.css';
          document.head.append(link);
        }
        const [{ Terminal }, { FitAddon }] = await Promise.all([import('/vendor/xterm/xterm.mjs'), import('/vendor/xterm/addon-fit.mjs')]);
        term = new Terminal({ fontSize: 12, scrollback: 5000, convertEol: false });
        fit = new FitAddon();
        term.loadAddon(fit);
        box.hidden = false;
        term.open(box);
        term.onData(type);
        term.onResize(({ cols, rows }) => { if (id !== null) host.rpc('system/terminal/resize', { id, cols, rows }).catch(() => {}); });
        new ResizeObserver(() => { if (!box.hidden) fit.fit(); }).observe(box);
      }
      box.hidden = false;
      fit.fit();
      const reply = await host.rpc('system/terminal/open', { cols: term.cols, rows: term.rows }).catch((error) => ({ ok: false, error: error.message }));
      if (!reply.ok) {
        term.write(`[열기 실패: ${reply.error}]\r\n`);
        return false;
      }
      id = reply.id;
      toggle.textContent = '터미널 닫기';
      term.focus();
      return true;
    })();
    try { return await opening; } finally { opening = null; }
  };

  host.onTopic('system/terminal/out', (message) => {
    let value;
    try { value = JSON.parse(message.data); } catch { return; }
    if (id === null || value.id !== id) return;
    if (value.exit !== undefined) {
      term.write(`\r\n[셸 끝: exit ${value.exit}${value.reason ? ` · ${value.reason === 'idle' ? '입력 없음' : value.reason}` : ''}]\r\n`);
      id = null;
      toggle.textContent = '터미널 열기';
    } else {
      term.write(value.data);
    }
  });

  const run = async (preset) => {
    if (preset.confirm && !window.confirm(`${preset.title}: ${preset.confirm}\n\n${preset.cmd}`)) return;
    if (!(await open())) return;
    if (preset.oneShot) {
      const reply = await host.rpc('system/command', { cmd: preset.cmd, timeout_s: 4 }).catch((error) => ({ ok: false, output: error.message }));
      term.write(`\r\n[${preset.title}] ${String(reply.output ?? reply.error ?? '').replace(/\n/g, '\r\n')}\r\n`);
      return;
    }
    type(`${preset.cmd}\r`);
  };

  const saved = () => { try { return JSON.parse(localStorage.getItem(SAVED_KEY)) || []; } catch { return []; } };
  const toggle = element('button', '', '터미널 열기');
  toggle.addEventListener('click', () => {
    if (id === null) { open(); return; }
    host.rpc('system/terminal/close', { id }).catch(() => {});  // {id, exit} 가 오면 정리된다
  });
  const render = () => {
    const add = element('button', '', '+ 버튼');
    add.title = '명령을 버튼으로 저장 (이 브라우저에만)';
    add.addEventListener('click', () => {
      const cmd = window.prompt('터미널에 칠 명령');
      if (!cmd) return;
      const title = window.prompt('버튼 이름', cmd.slice(0, 20));
      if (!title) return;
      localStorage.setItem(SAVED_KEY, JSON.stringify([...saved(), { title, cmd }]));
      render();
    });
    const made = saved().map((preset, index) => {
      const button = element('button', '', preset.title);
      button.title = preset.cmd;
      button.addEventListener('click', () => run(preset));
      button.addEventListener('contextmenu', (event) => {
        event.preventDefault();
        if (!window.confirm(`버튼 '${preset.title}' 지우기?`)) return;
        localStorage.setItem(SAVED_KEY, JSON.stringify(saved().filter((_, i) => i !== index)));
        render();
      });
      return button;
    });
    buttons.replaceChildren(toggle, ...PRESETS.map((preset) => {
      const button = element('button', preset.confirm ? 'danger' : '', preset.title);
      button.title = preset.cmd;
      button.addEventListener('click', () => run(preset));
      return button;
    }), ...made, add);
  };
  render();
}

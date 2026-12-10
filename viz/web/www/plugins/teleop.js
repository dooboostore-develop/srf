import { button, buttonRow, row } from './util.js';

export function init(host) {
  const body = host.addPanel('Teleop');
  const speed = row(body, 'speed');
  const linearInput = document.createElement('input');
  linearInput.type = 'range';
  linearInput.min = '0.05';
  linearInput.max = '0.30';
  linearInput.step = '0.01';
  linearInput.value = '0.18';
  const angularInput = document.createElement('input');
  angularInput.type = 'range';
  angularInput.min = '0.3';
  angularInput.max = '1.8';
  angularInput.step = '0.05';
  angularInput.value = '0.8';
  const linearValue = document.createElement('span');
  const angularValue = document.createElement('span');
  linearValue.className = 'muted';
  angularValue.className = 'muted';
  linearInput.style.width = '100%';
  angularInput.style.width = '100%';
  speed.style.display = 'grid';
  speed.style.gridTemplateColumns = 'minmax(0, 1fr) 62px';
  speed.style.gap = '4px';
  speed.replaceChildren(linearInput, linearValue, angularInput, angularValue);
  const syncSpeed = () => {
    const linear = Number(linearInput.value);
    const angular = Number(angularInput.value);
    linearValue.textContent = `${linear.toFixed(2)} m/s`;
    angularValue.textContent = `${angular.toFixed(2)} rad/s`;
    host.setTeleopSpeed(linear, angular);
  };
  linearInput.addEventListener('input', syncSpeed);
  angularInput.addEventListener('input', syncSpeed);
  syncSpeed();

  const buttons = buttonRow(body);
  let timer = null;
  let linear = 0;
  let angular = 0;

  function send() { host.sendTwist('cmd_vel_teleop', linear, angular); }
  function start(nextLinear, nextAngular) {
    linear = nextLinear;
    angular = nextAngular;
    if (timer) clearInterval(timer);
    send();
    timer = setInterval(send, 50);
  }
  function stop() {
    if (timer) clearInterval(timer);
    timer = null;
    linear = 0;
    angular = 0;
    host.sendTwist('cmd_vel_teleop', 0, 0);
  }
  // 누르고 있던 게 아니면 0 을 보내지 않는다: 아무 데나 클릭할 때마다 teleop(twist_mux 우선순위 100) 0 이 나가 주행이 0.5 s 씩 멈췄다
  function release() { if (timer) stop(); }

  const forward = button(buttons, '↑', () => {});
  const left = button(buttons, '←', () => {});
  const stopButton = button(buttons, 'STOP', stop, 'danger');
  const right = button(buttons, '→', () => {});
  const back = button(buttons, '↓', () => {});
  const layout = document.createElement('div');
  layout.className = 'btn-row';
  layout.append(left, stopButton, right);
  forward.remove();
  back.remove();
  body.append(forward, layout, back);

  function bind(node, linearValue, angularValue) {
    node.addEventListener('pointerdown', (event) => {
      event.preventDefault();
      node.setPointerCapture(event.pointerId);
      start(linearValue(), angularValue());
    });
    node.addEventListener('pointerup', release);
    node.addEventListener('pointercancel', release);
    node.addEventListener('pointerleave', (event) => {
      if (event.buttons === 0) release();
    });
  }

  bind(forward, () => Number(linearInput.value), () => 0);
  bind(back, () => -Number(linearInput.value) * 0.65, () => 0);
  bind(left, () => 0, () => Number(angularInput.value));
  bind(right, () => 0, () => -Number(angularInput.value));

  // 포인터 업이 버튼 밖에서 발생해도 반드시 정지한다. (버튼이 눌린 채
  // timer가 계속 도는 것을 막는 안전장치)
  window.addEventListener('pointerup', release, true);
  window.addEventListener('pointercancel', release, true);
  window.addEventListener('blur', release);
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) release();
  });
}

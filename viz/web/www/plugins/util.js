export function element(tag, className = '', text = '') {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text) node.textContent = text;
  return node;
}

export function row(parent, label) {
  const wrapper = element('div', 'field');
  const left = element('label', '', label);
  const right = element('div', 'value', '-');
  wrapper.append(left, right);
  parent.append(wrapper);
  return right;
}

export function button(parent, label, onClick, className = '') {
  const node = element('button', className, label);
  node.type = 'button';
  node.addEventListener('click', onClick);
  parent.append(node);
  return node;
}

export function buttonRow(parent) {
  const wrapper = element('div', 'btn-row');
  parent.append(wrapper);
  return wrapper;
}

export function select(parent, options = []) {
  const node = element('select');
  for (const option of options) {
    const item = document.createElement('option');
    item.value = option.value ?? option;
    item.textContent = option.label ?? option;
    node.append(item);
  }
  parent.append(node);
  return node;
}

export function input(parent, placeholder = '') {
  const node = element('input');
  node.placeholder = placeholder;
  parent.append(node);
  return node;
}

export function parseFields(text) {
  const values = new Map();
  for (const part of String(text || '').split(';')) {
    const equals = part.indexOf('=');
    if (equals > 0) values.set(part.slice(0, equals), part.slice(equals + 1));
  }
  return values;
}

export function setLevel(node, text, level = '') {
  node.textContent = text;
  // nowrap 등 다른 클래스를 지우지 않고 레벨 클래스만 교체한다.
  node.classList.add('value');
  node.classList.remove('ok', 'warn', 'bad');
  if (level) node.classList.add(level);
}

export function number(value, digits = 3) {
  const parsed = Number(value);
  return Number.isFinite(parsed) ? parsed.toFixed(digits) : '-';
}

// 숫자 입력 다이얼로그 (클릭 → 확인). const open = numberDialog(panelBody); const v = await open('제목', 지금값) — 취소면 null
export function numberDialog(parent) {
  const editDialog = document.createElement('dialog');
  editDialog.className = 'edit-dialog';
  const editForm = document.createElement('form');
  const editTitle = document.createElement('div');
  editTitle.className = 'edit-title';
  const editCurrent = document.createElement('div');
  editCurrent.className = 'edit-current';
  const editLabel = document.createElement('label');
  const editCaption = document.createElement('span');
  editCaption.textContent = '새 값';
  const editInput = document.createElement('input');
  editInput.type = 'number';
  editInput.step = 'any';
  editInput.required = true;
  editLabel.append(editCaption, editInput);
  const editButtons = document.createElement('div');
  editButtons.className = 'btn-row';
  editForm.append(editTitle, editCurrent, editLabel, editButtons);
  editDialog.append(editForm);
  parent.append(editDialog);

  let editResolve = null;
  const finishEdit = (value) => {
    if (!editResolve) return;
    const resolve = editResolve;
    editResolve = null;
    if (editDialog.open) editDialog.close();
    resolve(value);
  };
  editForm.addEventListener('submit', (event) => {
    event.preventDefault();
    const value = Number(editInput.value);
    if (!Number.isFinite(value)) {
      editInput.reportValidity();
      return;
    }
    finishEdit(value);
  });
  editDialog.addEventListener('cancel', (event) => {
    event.preventDefault();
    finishEdit(null);
  });
  editDialog.addEventListener('close', () => finishEdit(null));
  const cancelEdit = document.createElement('button');
  cancelEdit.type = 'button';
  cancelEdit.textContent = '취소';
  cancelEdit.addEventListener('click', () => finishEdit(null));
  const applyEdit = document.createElement('button');
  applyEdit.type = 'button';
  applyEdit.className = 'primary';
  applyEdit.textContent = '확인';
  applyEdit.addEventListener('click', () => editForm.requestSubmit());
  editButtons.append(cancelEdit, applyEdit);

  return (caption, value) => new Promise((resolve) => {
    editResolve = resolve;
    editTitle.textContent = caption;
    editCurrent.textContent = `현재값: ${value}`;
    editCaption.textContent = '새 값';
    editInput.step = 'any';
    editInput.value = String(value);
    editDialog.showModal();
    editInput.focus();
    editInput.select();
  });
}

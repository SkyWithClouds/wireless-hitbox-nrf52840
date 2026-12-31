
// Inline paths keep the single-file configurator usable without network access.
const paths = {
  zoom: 'M17 10a7 7 0 1 1-14 0 7 7 0 1 1 14 0Zm-2 5 6 6M7 10h6m-3-3v6',
  undo: 'M9 4 3 10l6 6M3 10h11a6 6 0 0 1 6 6v3',
  redo: 'm15 4 6 6-6 6m6-6H10a6 6 0 0 0-6 6v3',
  usb: 'M12 22V3m-3 3 3-4 3 4m-3 10 6-4V9m-6 10-6-4v-4m11-4h2v2h-2zM5 10a1 1 0 1 0 2 0 1 1 0 1 0-2 0',
  moon: 'M21 13a9 9 0 0 1-10-10 9.1 9.1 0 1 0 10 10Z',
  download: 'M12 3v12m-5-5 5 5 5-5M4 16v4h16v-4',
  upload: 'M12 15V3M7 8l5-5 5 5M4 16v4h16v-4',
  save: 'M4 3h13l4 4v14H3V3ZM8 3v6h8V3M7 21v-7h10v7',
  folder: 'M3 5h7l2 2h9v13H3ZM3 10h18',
  layout: 'M3 4h18v16H3ZM3 10h18M10 10v10',
  list: 'M8 5h13M8 12h13M8 19h13M3 5h1M3 12h1M3 19h1',
  chip: 'M5 5h14v14H5ZM9 9h6v6H9ZM9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3m14-6h3m-3 6h3',
  plus: 'M12 4v16M4 12h16', left: 'm15 6-6 6 6 6', right: 'm9 6 6 6-6 6',
  edit: 'M4 16 17 3l4 4L8 20l-5 1Zm10-10 4 4',
  pulse: 'M2 12h5l3-9 4 18 3-9h5',
  target: 'M20 12a8 8 0 1 1-16 0 8 8 0 1 1 16 0ZM12 2v5m0 10v5M2 12h5m10 0h5',
  trash: 'M3 6h18M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7m4-7v7',
};
export function initializeControls(open) {
  for (const button of document.querySelectorAll('[data-icon]')) {
    const svg = document.createElementNS('http://www.w3.org/2000/svg','svg');
    svg.setAttribute('viewBox','0 0 24 24');
    svg.setAttribute('aria-hidden','true');
    svg.classList.add('icon');
    const path = document.createElementNS(svg.namespaceURI,'path');
    path.setAttribute('d',paths[button.dataset.icon]);
    svg.append(path);
    button.prepend(svg);
  }
  for (const dialog of document.querySelectorAll('dialog')) {
    const close = document.createElement('button');
    close.className = 'close';
    close.textContent = '×';
    close.setAttribute('aria-label', '关闭');
    close.onclick = () => dialog.close();
    dialog.prepend(close);
    dialog.onclose = () => {
      if (dialog.contains(document.querySelector('#toast'))) document.body.append(document.querySelector('#toast'));
    };
  }
  for (const button of document.querySelectorAll('[data-open],[data-view]'))
    button.onclick = () => open(button.dataset.open || button.dataset.view);
  function closeMenus(except) {
    for (const menu of document.querySelectorAll('.menu[open]'))
      if (menu !== except) menu.open = false;
  }
  document.addEventListener('click', e => closeMenus(e.target.closest('.menu summary')?.parentElement));
  document.addEventListener('keydown', e => { if (e.key === 'Escape') closeMenus(); });
}

export function readLibrary() {
  const data = JSON.parse(localStorage.getItem('hitbox.v1.library') || '[]');
  if (!Array.isArray(data)) throw Error('本地配置库格式错误');
  return data;
}
export function storeLibrary(list) {
  localStorage.setItem('hitbox.v1.library', JSON.stringify(list));
}

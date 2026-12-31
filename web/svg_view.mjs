import { actions } from './schema.mjs';
const ns = 'http://www.w3.org/2000/svg';
const make = (tag, attrs = {}) => {
  const e = document.createElementNS(ns, tag);
  for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
  return e;
};
export function renderBoard(svg, profile, { selected = -1, pressed = 0, select = () => {} } = {}) {
  svg.replaceChildren();
  const { width, height, corner_radius: r } = profile.layout.board;
  svg.setAttribute('viewBox', `-8 -8 ${width + 16} ${height + 16}`);
  svg.setAttribute('aria-label', `${width} × ${height} 毫米键盘布局`);
  svg.append(make('rect', { x: 0, y: 0, width, height, rx: r, class: 'board' }));
  for (const cut of profile.layout.cutouts || []) {
    const e = make('rect', {
      x: cut.x,
      y: cut.y,
      width: cut.w,
      height: cut.h,
      rx: cut.r || 0,
      class: 'cutout',
    });
    const title = make('title');
    title.textContent = cut.label || '开孔';
    e.append(title);
    svg.append(e);
    if (cut.label === 'BAT' && cut.w >= 22 && cut.h >= 16) {
      const battery = make('g',{class:'symbol',transform:'translate(' + (cut.x+cut.w/2) + ' ' + (cut.y+cut.h/2) + ')'});
      battery.append(make('rect',{x:-5,y:-5,width:10,height:5.5,rx:0.8}),
        make('path',{d:'M6 -3.5v2 M-3 -3.5v2 M-1 -3.5v2 M1 -3.5v2'}));
      const text = make('text',{y:5.5,'text-anchor':'middle'});
      text.textContent = 'BAT';
      battery.append(text);
      svg.append(battery);
    }
  }
  if (profile.layout.oled_box) {
    const o = profile.layout.oled_box;
    svg.append(
      make('rect', {
        x: o.x,
        y: o.y,
        width: o.w,
        height: o.h,
        rx: 1,
        class: 'oled-box',
        transform: 'rotate(' + (o.rot || 0) + ' ' + (o.x + o.w / 2) + ' ' + (o.y + o.h / 2) + ')',
      }),
    );
  }
  for (const [index, key] of profile.keys.entries()) {
    const g = make('g', {
      class: `key ${index === selected ? 'selected' : ''} ${pressed & (1 << actions.indexOf(key.action)) ? 'pressed' : ''}`,
      'data-slot': actions.indexOf(key.action),
      tabindex: 0,
      role: 'button',
      'aria-label': `${key.label} ${key.action}`,
    });
    const shape =
      key.shape === 'circle'
        ? make('circle', { cx: key.x, cy: key.y, r: key.d / 2 })
        : make('rect', {
            x: key.x - key.w / 2,
            y: key.y - key.h / 2,
            width: key.w,
            height: key.h,
            transform: key.rot ? `rotate(${key.rot} ${key.x} ${key.y})` : '',
          });
    const direction = actions.indexOf(key.action) < 4;
    g.classList.toggle('direction',direction);
    const tip = make('title');
    tip.textContent = [key.id,key.label,key.action,key.gpio].join(' · ');
    g.append(tip);
    if (key.shape === 'circle') {
      g.append(make('circle',{cx:key.x,cy:key.y+0.32,r:key.d/2+0.58,class:'socket'}));
    } else shape.setAttribute('rx',0.8);
    g.append(shape);
    const inside = key.shape === 'circle' && key.d >= 15;
    const label = make('text', {
      x: key.x,
      y: inside ? key.y - 1.4 : key.y,
      style: 'font-size:' + Math.min(4.6, ((key.d || key.w) * 1.35) / [...key.label].length) + 'px',
      'text-anchor': 'middle',
      'dominant-baseline': 'middle',
    });
    const arrows = {U:'↑',D:'↓',L:'←',R:'→'};
    const arrow = direction && Object.hasOwn(arrows,key.label);
    label.classList.toggle('arrow',arrow);
    label.textContent = arrow ? arrows[key.label] : key.label;
    g.append(label);
    const extent = key.shape === 'circle' ? key.d : key.h;
    const small = make('text', {
      x: key.x,
      y: inside
        ? key.y + 4.5
        : key.y + extent / 2 + 3 >= height
          ? key.y - extent / 2 - 1
          : key.y + extent / 2 + 3,
      ...(inside ? { style: 'font-size:2.65px' } : {}),
      'text-anchor': 'middle',
      class: 'pin-label',
    });
    small.textContent = key.gpio || 'NONE';
    g.append(small);
    g.addEventListener('click', () => select(index));
    g.addEventListener('keydown', (e) => {
      if (e.key === 'Enter' || e.key === ' ') {
        e.preventDefault();
        select(index);
        svg.querySelectorAll('.key')[index]?.focus({preventScroll:true});
      }
    });
    svg.append(g);
  }
}

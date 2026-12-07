import { Editor } from '../../web/dist/editor.js';

const $ = id => document.getElementById(id);
const canvas = $('surface');
const gl = new URLSearchParams(location.search).get('backend') === '2d' ? null : canvas.getContext('webgl2');
const kind = gl ? 'gl2' : '2d';
const context = gl ?? canvas.getContext('2d');
if (!context) throw new Error('No drawing context available');
const editor = new Editor(1, 1, context, kind);
editor.setTool('line');
editor.setSnap(true);
editor.setText($('label-text').value);
$('backend').textContent = kind.toUpperCase();
const hints = {
  line: 'Pick two points or drag', circle: 'Pick a center and a rim point',
  rectangle: 'Pick opposite corners', arc: 'Pick center, start, then end',
  dimension: 'Pick the two points to measure', text: 'Enter a label, then click to place it',
  polygon: 'Pick vertices, then press Enter to close', polyline: 'Pick vertices, then press Enter',
  point: 'Click to place a point', pan: 'Drag to pan', select: 'Click geometry or drag a selection box'
};
let position = [0, 0];
let queued = 0;
function redraw() {
  if (queued) return;
  queued = requestAnimationFrame(() => {
    queued = 0;
    editor.render();
    const world = editor.screenToWorld(...position);
    $('coords').textContent = 'X ' + world.x.toFixed(2) + '   Y ' + world.y.toFixed(2);
    $('objects').textContent = String(editor.shapeCount).padStart(3, '0');
    $('zoom').textContent = 'ZOOM ' + editor.zoom.toFixed(2) + '×';
  });
}
function button(title, action) {
  const node = document.createElement('button');
  node.textContent = title;
  node.onclick = action;
  return node;
}
function controls() {
  const current = editor.tool;
  for (const tool of document.querySelectorAll('[data-tool]'))
    tool.setAttribute('aria-pressed', String(tool.dataset.tool === current));
  $('snap').setAttribute('aria-pressed', String(editor.snap));
  $('snap-status').textContent = editor.snap ? 'SNAP ON' : 'SNAP OFF';
  $('tool-status').textContent = current.toUpperCase();
  $('hint').textContent = hints[current];
  $('label-control').hidden = current !== 'text';
  $('layer-list').replaceChildren(...editor.getLayers().map((layer, i) => {
    const row = document.createElement('div');
    row.className = 'layer-row';
    const name = button(editor.layerName(i), () => { editor.setActiveLayer(i); controls(); });
    name.className = 'layer-name';
    name.dataset.current = String(i === editor.activeLayer);
    const toggles = ['visible', 'locked'].map(key => {
      const node = button(key === 'visible' ? 'Show' : 'Lock', () => {
        editor.setLayer(i, {...layer, [key]: !layer[key]}); controls();
      });
      node.setAttribute('aria-label', key + ' ' + name.textContent);
      node.setAttribute('aria-pressed', String(layer[key]));
      return node;
    });
    row.append(name, ...toggles);
    return row;
  }));
  redraw();
}
const resize = new ResizeObserver(() => {
  const r = canvas.getBoundingClientRect();
  canvas.width = Math.max(1, Math.round(r.width * devicePixelRatio));
  canvas.height = Math.max(1, Math.round(r.height * devicePixelRatio));
  editor.resize(canvas.width, canvas.height);
  redraw();
});
resize.observe(canvas);
for (const tool of document.querySelectorAll('[data-tool]'))
  tool.onclick = () => { editor.setTool(tool.dataset.tool); controls(); };
$('label-text').oninput = e => editor.setText(e.target.value);
$('snap').onclick = () => { editor.setSnap(!editor.snap, editor.snapSpacing); controls(); };
$('add-layer').onclick = () => { editor.setActiveLayer(editor.addLayer()); controls(); };
$('undo').onclick = () => { editor.undo(); controls(); };
$('redo').onclick = () => { editor.redo(); controls(); };
$('delete').onclick = () => { editor.deleteSelected(); redraw(); };
$('new').onclick = () => { editor.newDocument(); $('document-name').textContent = 'UNTITLED'; controls(); };
$('open').onclick = () => $('file').click();
$('file').onchange = async e => {
  const file = e.target.files[0];
  if (!file) return;
  try {
    editor.load(await file.text());
    $('document-name').textContent = file.name;
    controls();
  } catch (error) { $('hint').textContent = error.message; }
  finally { e.target.value = ''; }
};
$('save').onclick = () => {
  const url = URL.createObjectURL(new Blob([editor.save()], {type:'application/json'}));
  const link = document.createElement('a');
  link.href = url;
  link.download = $('document-name').textContent === 'UNTITLED' ? 'drawing.ccad' : $('document-name').textContent;
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
};
for (const phase of ['down', 'move', 'up', 'cancel']) {
  canvas.addEventListener('pointer' + phase, event => {
    if (!event.isPrimary) return;
    const r = canvas.getBoundingClientRect();
    position = [(event.clientX-r.left)*canvas.width/r.width, (event.clientY-r.top)*canvas.height/r.height];
    if (phase === 'down') { document.activeElement?.blur(); canvas.setPointerCapture(event.pointerId); }
    editor.inputPointer(phase, ...position, ['primary','middle','secondary'][event.button] ?? 'primary');
    redraw();
  });
}
canvas.oncontextmenu = event => event.preventDefault();
canvas.addEventListener('wheel', event => {
  event.preventDefault();
  const r = canvas.getBoundingClientRect();
  editor.inputScroll((event.clientX-r.left)*canvas.width/r.width, (event.clientY-r.top)*canvas.height/r.height,
    event.deltaY * (event.deltaMode === 1 ? 16 : event.deltaMode === 2 ? r.height : 1));
  redraw();
}, {passive:false});
window.addEventListener('keydown', event => {
  if (event.target instanceof HTMLInputElement || event.altKey) return;
  if (editor.inputKey(event.key, event.ctrlKey || event.metaKey, event.shiftKey)) {
    event.preventDefault(); controls();
  }
});
controls();

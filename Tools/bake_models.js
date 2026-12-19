// Run with Node to regenerate TideDemoData.inl. Use --check for a read-only test.
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const assert = require('node:assert/strict');

const source = path.join(__dirname, 'preview', 'models.js');
const output = path.resolve(__dirname, '../TideLite/Source/TideLite/Private/TideDemoData.inl');
const context = {};
vm.runInNewContext(fs.readFileSync(source, 'utf8'), context, {filename: source});
const poses = [
  ['Boat', 0],
  ['Dolphin', 0.51], // downward tail beat, pitch follows the actor's trajectory
  ['Crate', 0],
  ['Swimmer', 1.60 * Math.PI] // raised elbow, recovering hand ahead of the shoulder
];

function quantize(point) {
  assert(Array.isArray(point) && point.length === 3 && point.every(Number.isFinite));
  return point.map(x => {
    const mm = Math.sign(x) * Math.round(Math.abs(x) * 1000);
    assert(mm >= -32768 && mm <= 32767, 'Point does not fit signed 16-bit millimetres');
    return mm;
  });
}

function normal(a, b, c) {
  const [x,y,z] = b.map((v,i) => v - a[i]);
  const [u,v,w] = c.map((v,i) => v - a[i]);
  return [y*w-z*v, z*u-x*w, x*v-y*u];
}

function bake([name, phase], type) {
  const points = [], faces = [], ids = new Map();
  let removed = 0;
  function index(p) {
    const key = p.join(',');
    if (!ids.has(key)) {
      assert(points.length < 65536, 'Face index does not fit unsigned short');
      ids.set(key, points.length);
      points.push(p);
    }
    return ids.get(key);
  }
  context.tideModel(type, phase, (a,b,c,color) => {
    assert.match(color, /^#[0-9a-f]{6}$/i);
    const raw = [a,b,c];
    const mm = raw.map(quantize);
    const n = normal(...mm);
    if (n.every(v => v === 0)) {
      removed++;
      return;
    }
    const n0 = normal(...raw);
    assert(n.reduce((dot,v,i) => dot + v*n0[i], 0) > 0, name + ' winding reversed by rounding');
    const rgb = [1,3,5].map(i => parseInt(color.slice(i,i+2), 16));
    faces.push([...mm.map(index), ...rgb]);
  });
  assert(faces.length > 0 && faces.length <= 2147483647);
  for (const [a,b,c] of faces) {
    assert(normal(points[a], points[b], points[c]).some(v => v !== 0), 'Degenerate output face');
  }
  console.log(`${name}: ${points.length} points, ${faces.length} faces, ${removed} removed`);
  return {name, points, faces};
}

function array(type, name, entries) {
  const lines = [`static constexpr ${type} ${name}[] = {`];
  for (let i=0; i<entries.length; i+=3) {
    lines.push('    ' + entries.slice(i,i+3).map(row => '{'+row.join(',')+'},').join(' '));
  }
  lines.push('};', '');
  return lines.join('\n');
}

const meshes = poses.map(bake);
const lines = [
  '// Generated with node Tools/bake_models.js from Tools/preview/models.js.',
  '// Local millimetres and sRGB bytes. Faces retain the source winding.',
  '#pragma once',
  'namespace tide_demo {',
  'struct Point { short x, y, z; };',
  'struct Face { unsigned short a,b,c; unsigned char r,g,b8; };',
  'struct Model { const Point* points; const Face* faces; int count; };',
  ''
];
for (const {name, points, faces} of meshes) {
  lines.push(array('Point', name+'Points', points), array('Face', name+'Faces', faces));
}
lines.push('static constexpr Model Models[4] = {');
for (const {name, faces} of meshes) {
  lines.push(`    {${name}Points, ${name}Faces, ${faces.length}},`);
}
lines.push('};', '} // namespace tide_demo', '');
const generated = lines.join('\n');
if (process.argv.includes('--check')) {
  assert(fs.readFileSync(output,'utf8').replace(/\r\n/g,'\n') === generated,
    'Stale mesh data. Run node Tools/bake_models.js.');
} else {
  fs.mkdirSync(path.dirname(output),{recursive:true});
  fs.writeFileSync(output, generated);
}

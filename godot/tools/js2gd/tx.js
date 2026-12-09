// JS (canvas art module) -> GDScript translator for the Dead Air port.
// Handles the subset used by art.js: an IIFE module with function declarations,
// registries of function expressions (P.x = function ...), canvas 2D calls, plain data.
const acorn = require('acorn');
const fs = require('fs');

const RESERVED = new Set(['in', 'is', 'as', 'var', 'func', 'class', 'signal', 'match', 'self', 'tool', 'pass', 'not', 'and', 'or', 'const', 'enum', 'static', 'extends', 'preload', 'await', 'yield', 'breakpoint', 'print', 'range', 'str', 'len', 'min', 'max', 'abs', 'floor', 'ceil', 'round', 'sign', 'clamp', 'wrap', 'step', 'char', 'hash', 'sin', 'cos', 'tan', 'sqrt', 'pow', 'lerp', 'int', 'float', 'bool', 'load', 'type', 'name', 'seed', 'fmod', 'snapped', 'is_nan', 'inf', 'nan', 'set', 'get', 'call', 'draw', 'free', 'show', 'hide', 'queue', 'owner', 'position', 'scale', 'rotation', 'transform', 'visible', 'modulate', 'material', 'Color', 'Rect2', 'Vector2', 'Image', 'Canvas', 'Ctx', 'Grad', 'PI', 'TAU', 'INF', 'NAN', 'log', 'exp']);
const MATH = { sin: 'sin', cos: 'cos', tan: 'tan', sqrt: 'sqrt', abs: 'absf', floor: 'floorf', ceil: 'ceilf', round: 'roundf', min: 'min', max: 'max', atan2: 'atan2', atan: 'atan', pow: 'pow', exp: 'exp', log: 'log', asin: 'asin', acos: 'acos', hypot: 'Vector2(%0, %1).length' };
const CTX_PROPS = { globalAlpha: 'alpha', globalCompositeOperation: 'comp', lineWidth: 'line_width', lineCap: 'line_cap', lineJoin: 'line_join', textAlign: 'text_align', fillStyle: 'fillStyle', strokeStyle: 'strokeStyle', font: 'font_css', width: 'width', height: 'height', data: 'data' };
const CTX_IGNORE = new Set(['imageSmoothingEnabled', 'textBaseline', 'miterLimit']);

function rn(n) { return RESERVED.has(n) ? n + '_' : n; }

class TX {
  constructor(src, opts) { this.src = src; this.o = opts; this.out = []; this.members = new Set(); this.funcs = new Map(); this.init = []; this.regs = new Set(opts.registries || []); }
  run() {
    const ast = acorn.parse(this.src, { ecmaVersion: 2020 });
    // find the IIFE: var Art = (function () { ... })();
    let body = null; const globals = [];
    for (const st of ast.body) {
      if (st.type === 'VariableDeclaration') for (const d of st.declarations) {
        if (d.init && d.init.type === 'CallExpression' && d.init.callee.type === 'FunctionExpression') body = d.init.callee.body.body;
        else globals.push(d);
      }
    }
    // pass 1: collect function declarations, registry members and module vars
    for (const st of body) {
      if (st.type === 'FunctionDeclaration') this.funcs.set(st.id.name, rn(st.id.name));
      if (st.type === 'VariableDeclaration') for (const d of st.declarations) {
        if (d.id.name === 'A') { if (d.init && d.init.type === 'ObjectExpression') d.init.properties.forEach(p => this.members.add(p.key.name)); continue; }
        if (d.init && d.init.type === 'FunctionExpression') this.funcs.set(d.id.name, rn(d.id.name)); else this.members.add(d.id.name);
      }
      if (st.type === 'ExpressionStatement' && st.expression.type === 'AssignmentExpression') {
        const L = st.expression.left, R = st.expression.right;
        if (L.type === 'MemberExpression' && !L.computed && L.object.type === 'Identifier' && R.type === 'FunctionExpression') {
          const reg = L.object.name, key = L.property.name;
          if (reg === 'A') this.funcs.set('A.' + key, rn(key)); else { this.regs.add(reg); this.funcs.set(reg + '.' + key, reg + '_' + key); }
        }
        if (L.type === 'MemberExpression' && !L.computed && L.object.type === 'Identifier' && L.object.name === 'A' && R.type !== 'FunctionExpression') {
          if (!(R.type === 'Identifier' && (this.funcs.has(R.name) || this.members.has(R.name)))) this.members.add(L.property.name);
        }
      }
    }
    // A.<k> = value assigned anywhere (e.g. A.cam inside drawRoomBG) is module state
    const scan = n => { if (!n || typeof n.type !== 'string') return;
      if (n.type === 'AssignmentExpression' && n.left.type === 'MemberExpression' && !n.left.computed && n.left.object.type === 'Identifier' && n.left.object.name === 'A' && n.right.type !== 'FunctionExpression' && !this.funcs.has('A.' + n.left.property.name)) {
        const R = n.right; if (!(R.type === 'Identifier' && this.funcs.has(R.name))) this.members.add(n.left.property.name); }
      for (const k of Object.keys(n)) { const v = n[k]; if (Array.isArray(v)) v.forEach(scan); else if (v && typeof v.type === 'string') scan(v); } };
    body.forEach(scan);
    this.globalTypes = new Map();
    const scan2 = n => { if (!n || typeof n.type !== 'string') return;
      if (n.type === 'AssignmentExpression' && n.left.type === 'Identifier' && this.members.has(n.left.name) && n.right.type === 'CallExpression' && n.right.callee.type === 'MemberExpression') {
        const m = n.right.callee.property.name; if (m === 'getContext') this.globalTypes.set(n.left.name, 'ctx'); if (m === 'createElement') this.globalTypes.set(n.left.name, 'canvas'); }
      for (const k of Object.keys(n)) { const v = n[k]; if (Array.isArray(v)) v.forEach(scan2); else if (v && typeof v.type === 'string') scan2(v); } };
    body.forEach(scan2);
    const o = this.out;
    o.push('extends Node');
    o.push('## Generated from art.js by tools/js2gd (then hand-fixed where noted). Procedural pixel art for Dead Air.');
    o.push('# gdlint: disable');
    for (const d of globals) o.push(`const ${d.id.name} = ${this.expr(d.init)}`);
    for (const m of this.members) o.push(`var ${rn(m)}: Variant = null`);
    // registries
    for (const r of this.regs) if (!this.members.has(r)) o.push(`var ${rn(r)}: Dictionary = {}`);
    // pass 2: emit
    const initLines = [];
    for (const st of body) {
      if (st.type === 'FunctionDeclaration') { this.fn(st.id.name, st.params, st.body); continue; }
      if (st.type === 'ReturnStatement') continue;
      if (st.type === 'VariableDeclaration') {
        for (const d of st.declarations) {
          if (d.id.name === 'A') { if (d.init && d.init.type === 'ObjectExpression') for (const p of d.init.properties) initLines.push(`${rn(p.key.name || p.key.value)} = ${this.expr(p.value)}`); continue; }
          if (d.init && d.init.type === 'FunctionExpression') { this.fn(d.id.name, d.init.params, d.init.body); continue; }
          if (d.init) initLines.push(`${rn(d.id.name)} = ${this.expr(d.init, { top: true })}`);
        }
        continue;
      }
      if (st.type === 'ExpressionStatement' && st.expression.type === 'AssignmentExpression') {
        const L = st.expression.left, R = st.expression.right;
        if (L.type === 'MemberExpression' && !L.computed && L.object.type === 'Identifier' && R.type === 'FunctionExpression') {
          const reg = L.object.name, key = L.property.name;
          const fname = reg === 'A' ? rn(key) : reg + '_' + key;
          this.fn(fname, R.params, R.body, true);
          if (reg !== 'A') initLines.push(`${rn(reg)}[${JSON.stringify(key)}] = ${fname}`);
          continue;
        }
        if (L.type === 'MemberExpression' && !L.computed && L.object.type === 'Identifier' && L.object.name === 'A') {
          if (R.type === 'Identifier' && (this.funcs.has(R.name) || (this.members.has(R.name) && R.name === L.property.name))) continue;
          initLines.push(`${rn(L.property.name)} = ${this.expr(R, { top: true })}`); continue;
        }
      }
      // any other top-level statement runs at init
      this.scope = this.newScope([]); const save = this.out; this.out = []; this.stmt(st, 1); initLines.push(...this.out.map(l => l.replace(/^\t/, ''))); this.out = save;
    }
    o.push('');
    o.push('func _init() -> void:');
    o.push('\t_setup()');
    o.push('');
    o.push('func _setup() -> void:');
    if (!initLines.length) o.push('\tpass');
    for (const l of initLines) o.push('\t' + l);
    o.push(RUNTIME);
    return o.join('\n') + '\n';
  }
  newScope(params) { return { vars: new Set(), params: new Set(params), types: new Map(), loopVars: new Set(), fnLocals: new Set(), ranges: new Set() }; }
  // ------------------------------------------------------------------ functions
  fn(name, params, body, isReg) {
    const fname = this.funcs.get(name) || rn(name.replace('.', '_'));
    const pnames = params.map(p => p.name);
    const sc = this.newScope(pnames);
    for (const p of pnames) if (/^(g|cg|HG|ctx|bg|lg)$/.test(p)) sc.types.set(p, 'ctx');
    this.collectVars(body, sc);
    this.scope = sc;
    const plist = pnames.map(p => rn(p) + ' = null');
    while (plist.length < 8) plist.push(`_a${plist.length} = null`);
    const save = this.out; this.out = [];
    this.out.push('');
    this.out.push(`func ${fname}(${plist.join(', ')}):`);
    const decl = [...sc.vars].filter(v => !sc.params.has(v) && !sc.ranges.has(v));
    if (decl.length) this.out.push('\tvar ' + decl.map(rn).join(', var ').replace(/, var /g, '; var '));
    const n0 = this.out.length;
    for (const st of body.body) this.stmt(st, 1);
    if (this.out.length === n0 && !decl.length) this.out.push('\tpass');
    save.push(...this.out); this.out = save;
  }
  collectVars(node, sc) {
    // function-scoped var hoisting; inner function expressions keep their own scope
    const walk = (n, inner) => {
      if (!n || typeof n.type !== 'string') return;
      if (n.type === 'FunctionDeclaration') { sc.vars.add(n.id.name); sc.fnLocals.add(n.id.name); return; }
      if (n.type === 'CallExpression' && n.callee.type === 'MemberExpression' && !n.callee.computed && n.callee.property.name === 'forEach' && n.arguments[0] && n.arguments[0].type === 'FunctionExpression') {
        // forEach callbacks become plain loops: their params and vars live in this scope
        walk(n.callee.object, inner); n.arguments[0].params.forEach(q => sc.vars.add(q.name)); walk(n.arguments[0].body, inner); return;
      }
      if (n.type === 'FunctionExpression') return; // handled separately (lambdas)
      if (n.type === 'VariableDeclarator') {
        sc.vars.add(n.id.name);
        if (n.init && n.init.type === 'CallExpression' && n.init.callee.type === 'MemberExpression') {
          const m = n.init.callee.property.name;
          if (m === 'getContext') sc.types.set(n.id.name, 'ctx');
          if (m === 'createLinearGradient' || m === 'createRadialGradient' || m === 'createPattern') sc.types.set(n.id.name, 'grad');
          if (m === 'createElement') sc.types.set(n.id.name, 'canvas');
          if (m === 'createImageData') sc.types.set(n.id.name, 'img');
        }
        if (n.init && n.init.type === 'FunctionExpression') sc.fnLocals.add(n.id.name);
        if (n.init && n.init.type === 'MemberExpression' && !n.init.computed && n.init.property.name === 'data') sc.types.set(n.id.name, 'data');
      }
      for (const k of Object.keys(n)) { if (k === 'type' || k === 'start' || k === 'end') continue; const v = n[k]; if (Array.isArray(v)) v.forEach(x => walk(x, inner)); else if (v && typeof v.type === 'string') walk(v, inner); }
    };
    walk(node, false);
    // decide which for-loops become range loops
    const assigned = new Map(), loopUse = new Map();
    const walk2 = (n, inFor) => {
      if (!n || typeof n.type !== 'string') return;
      if (n.type === 'CallExpression' && n.callee.type === 'MemberExpression' && !n.callee.computed && n.callee.property.name === 'forEach' && n.arguments[0] && n.arguments[0].type === 'FunctionExpression') {
        n.arguments[0].params.forEach(q => assigned.set(q.name, 9)); walk2(n.callee.object); walk2(n.arguments[0].body); return;
      }
      if (n.type === 'FunctionExpression') return;
      if (n.type === 'ForStatement') {
        const r = this.rangeOf(n); if (r) loopUse.set(r.v, (loopUse.get(r.v) || 0) + 1);
        walk2(n.body, r ? r.v : null); if (n.test) walk2(n.test); return;
      }
      if (n.type === 'AssignmentExpression' && n.left.type === 'Identifier') assigned.set(n.left.name, (assigned.get(n.left.name) || 0) + 1);
      if (n.type === 'UpdateExpression' && n.argument.type === 'Identifier') assigned.set(n.argument.name, (assigned.get(n.argument.name) || 0) + 1);
      if (n.type === 'VariableDeclarator' && n.init) assigned.set(n.id.name, (assigned.get(n.id.name) || 0) + 1);
      for (const k of Object.keys(n)) { if (k === 'type' || k === 'start' || k === 'end') continue; const v = n[k]; if (Array.isArray(v)) v.forEach(x => walk2(x, inFor)); else if (v && typeof v.type === 'string') walk2(v, inFor); }
    };
    walk2(node);
    for (const [v] of loopUse) if (!assigned.get(v) && !sc.params.has(v)) sc.ranges.add(v);
  }
  rangeOf(f) {
    let v, a;
    if (f.init && f.init.type === 'VariableDeclaration' && f.init.declarations.length === 1) { v = f.init.declarations[0].id.name; a = f.init.declarations[0].init; }
    else if (f.init && f.init.type === 'AssignmentExpression' && f.init.operator === '=' && f.init.left.type === 'Identifier') { v = f.init.left.name; a = f.init.right; }
    else return null;
    if (!a || !f.test || f.test.type !== 'BinaryExpression' || f.test.left.type !== 'Identifier' || f.test.left.name !== v) return null;
    let step = null; const u = f.update; if (!u) return null;
    if (u.type === 'UpdateExpression' && u.argument.name === v) step = u.operator === '++' ? 1 : -1;
    else if (u.type === 'AssignmentExpression' && u.left.name === v && (u.operator === '+=' || u.operator === '-=') && u.right.type === 'Literal' && Number.isInteger(u.right.value)) step = (u.operator === '+=' ? 1 : -1) * u.right.value;
    if (!step) return null;
    if (a.type === 'Literal' && !Number.isInteger(a.value)) return null;
    const op = f.test.operator; if (step > 0 && !(op === '<' || op === '<=')) return null; if (step < 0 && !(op === '>' || op === '>=')) return null;
    // the body must not assign the loop var
    let bad = false; const chk = n => { if (!n || typeof n.type !== 'string' || bad) return; if ((n.type === 'AssignmentExpression' && n.left.type === 'Identifier' && n.left.name === v) || (n.type === 'UpdateExpression' && n.argument.name === v)) bad = true; for (const k of Object.keys(n)) { const x = n[k]; if (Array.isArray(x)) x.forEach(chk); else if (x && typeof x.type === 'string') chk(x); } };
    chk(f.body); if (bad) return null;
    return { v, a, b: f.test.right, op, step };
  }
  // ------------------------------------------------------------------ statements
  ind(n) { return '\t'.repeat(n); }
  emit(n, s) { this.out.push(this.ind(n) + s); }
  block(st, n) { const n0 = this.out.length; if (st.type === 'BlockStatement') st.body.forEach(s => this.stmt(s, n)); else this.stmt(st, n); if (this.out.length === n0) this.emit(n, 'pass'); }
  stmt(st, n) {
    const sc = this.scope;
    switch (st.type) {
      case 'EmptyStatement': return;
      case 'BlockStatement': st.body.forEach(s => this.stmt(s, n)); return;
      case 'VariableDeclaration':
        for (const d of st.declarations) {
          if (!d.init) continue;
          if (d.init.type === 'FunctionExpression') { this.emit(n, `${rn(d.id.name)} = ${this.lambda(d.init, n)}`); continue; }
          this.emit(n, `${rn(d.id.name)} = ${this.expr(d.init)}`);
        }
        return;
      case 'ExpressionStatement': return this.exprStmt(st.expression, n);
      case 'ReturnStatement':
        if (st.argument && st.argument.type === 'AssignmentExpression') { this.exprStmt(st.argument, n); this.emit(n, 'return ' + this.lhs(st.argument.left)); return; }
        this.emit(n, st.argument ? 'return ' + this.expr(st.argument) : 'return'); return;
      case 'BreakStatement': this.emit(n, 'break'); return;
      case 'ContinueStatement': if (this.whileUpdate && this.whileUpdate.length) this.whileUpdate[this.whileUpdate.length - 1] && this.stmtFromUpdate(this.whileUpdate[this.whileUpdate.length - 1], n); this.emit(n, 'continue'); return;
      case 'IfStatement': {
        this.emit(n, 'if ' + this.expr(st.test, { bool: true }) + ':'); this.block(st.consequent, n + 1);
        let alt = st.alternate;
        while (alt && alt.type === 'IfStatement') { this.emit(n, 'elif ' + this.expr(alt.test, { bool: true }) + ':'); this.block(alt.consequent, n + 1); alt = alt.alternate; }
        if (alt) { this.emit(n, 'else:'); this.block(alt, n + 1); }
        return;
      }
      case 'ForStatement': {
        const r = this.rangeOf(st);
        if (r && sc.ranges.has(r.v)) {
          const a = this.expr(r.a, { int: true }); let b;
          const be = this.expr(r.b, { int: true }); const intB = r.b.type === 'Literal' && Number.isInteger(r.b.value);
          if (r.op === '<') b = intB ? be : `int(ceilf(${be}))`;
          else if (r.op === '<=') b = intB ? String(r.b.value + 1) : `int(floorf(${be})) + 1`;
          else if (r.op === '>') b = intB ? be : `int(floorf(${be}))`;
          else b = intB ? String(r.b.value - 1) : `int(ceilf(${be})) - 1`;
          const aa = (r.a.type === 'Literal') ? a : `int(${a})`;
          this.emit(n, `for ${rn(r.v)} in range(${aa}, ${b}${r.step !== 1 ? ', ' + r.step : ''}):`);
          this.whileUpdate = (this.whileUpdate || []); this.whileUpdate.push(null);
          this.block(st.body, n + 1); this.whileUpdate.pop();
          return;
        }
        if (st.init) { if (st.init.type === 'VariableDeclaration') this.stmt(st.init, n); else this.exprStmt(st.init, n); }
        this.emit(n, 'while ' + (st.test ? this.expr(st.test, { bool: true }) : 'true') + ':');
        this.whileUpdate = (this.whileUpdate || []); this.whileUpdate.push(st.update);
        this.block(st.body, n + 1);
        if (st.update) this.stmtFromUpdate(st.update, n + 1);
        this.whileUpdate.pop();
        return;
      }
      case 'FunctionDeclaration': this.emit(n, `${rn(st.id.name)} = ${this.lambda(st, n)}`); return;
      default: throw new Error('stmt ' + st.type + ' @' + st.start);
    }
  }
  stmtFromUpdate(u, n) { this.exprStmt(u, n); }
  exprStmt(e, n) {
    if (e.type === 'AssignmentExpression') {
      if (e.right.type === 'AssignmentExpression') { this.exprStmt(e.right, n); this.exprStmt({ type: 'AssignmentExpression', operator: e.operator, left: e.left, right: e.right.left }, n); return; }
      const L = this.lhs(e.left);
      if (L === null) return; // ignored canvas property
      if (e.left.type === 'MemberExpression' && !e.left.computed && this.isTyped(e.left.object) === 'ctx' && e.left.property.name === 'font') { this.emit(n, `${this.expr(e.left.object)}.set_font(${this.expr(e.right)})`); return; }
      const op = e.operator;
      if (op === '=') this.emit(n, `${L} = ${e.right.type === 'FunctionExpression' ? this.lambda(e.right, n) : this.expr(e.right)}`);
      else if (op === '/=') this.emit(n, `${L} = ${L} / float(${this.expr(e.right)})`);
      else if (op === '%=') this.emit(n, `${L} = fmod(${L}, ${this.expr(e.right)})`);
      else if (op === '|=') this.emit(n, `${L} = int(${L}) | int(${this.expr(e.right)})`);
      else if (op === '+=' && this.isStringy(e.right)) this.emit(n, `${L} = str(${L}) + ${this.expr(e.right)}`);
      else this.emit(n, `${L} ${op} ${this.expr(e.right)}`);
      return;
    }
    if (e.type === 'UpdateExpression') { this.emit(n, `${this.lhs(e.argument)} ${e.operator === '++' ? '+=' : '-='} 1`); return; }
    if (e.type === 'LogicalExpression' && e.operator === '&&') { this.emit(n, 'if ' + this.expr(e.left, { bool: true }) + ':'); this.exprStmt(e.right, n + 1); return; }
    if (e.type === 'LogicalExpression' && e.operator === '||') { this.emit(n, 'if not (' + this.expr(e.left, { bool: true }) + '):'); this.exprStmt(e.right, n + 1); return; }
    if (e.type === 'ConditionalExpression') { this.emit(n, 'if ' + this.expr(e.test, { bool: true }) + ':'); this.exprStmt(e.consequent, n + 1); this.emit(n, 'else:'); this.exprStmt(e.alternate, n + 1); return; }
    if (e.type === 'CallExpression' && e.callee.type === 'MemberExpression' && !e.callee.computed && e.callee.property.name === 'forEach') {
      const arr = this.expr(e.callee.object); const f = e.arguments[0];
      if (f.type === 'FunctionExpression') {
        const p = f.params.map(x => x.name); const tmp = '_arr' + (this.tmpN = (this.tmpN || 0) + 1);
        const iv = p[1] ? rn(p[1]) : '_i' + this.tmpN;
        // params of the callback become locals of the enclosing function
        for (const q of p) this.scope.vars.add(q);
        const inner = this.newScope([]); this.collectVars(f.body, inner);
        for (const v of inner.vars) if (!this.scope.vars.has(v) && !this.scope.params.has(v)) { this.scope.vars.add(v); this.lateDecl = (this.lateDecl || new Set()).add(v); }
        for (const [k, t] of inner.types) this.scope.types.set(k, t);
        for (const v of inner.ranges) this.scope.ranges.add(v);
        this.emit(n, `var ${tmp} = ${arr}`);
        this.emit(n, `for ${iv}_k in range(${tmp}.size()):`);
        if (p[1]) this.emit(n + 1, `${iv} = ${iv}_k`);
        this.emit(n + 1, `${rn(p[0])} = ${tmp}[${iv}_k]`);
        const save = this.inForEach; this.inForEach = true;
        const n0 = this.out.length; f.body.body.forEach(s => this.stmt(s, n + 1)); this.inForEach = save;
        // 'return' inside a forEach callback means 'continue'
        for (let i = n0; i < this.out.length; i++) if (/^\t*return$/.test(this.out[i]) && this.out[i].startsWith(this.ind(n + 1))) this.out[i] = this.out[i].replace('return', 'continue');
        return;
      }
    }
    this.emit(n, this.expr(e));
  }
  lambda(f, n) {
    // inline multi-line lambda; captures are by value in GDScript, fine for these helpers
    const p = f.params.map(x => rn(x.name) + ' = null');
    const sc = this.newScope(f.params.map(x => x.name)); this.collectVars(f.body, sc);
    for (const [k, t] of this.scope.types) if (!sc.types.has(k)) sc.types.set(k, t);
    for (const k of this.scope.fnLocals) sc.fnLocals.add(k);
    const outer = this.scope; this.scope = sc;
    const save = this.out; this.out = [];
    const decl = [...sc.vars].filter(v => !sc.params.has(v) && !sc.ranges.has(v));
    if (decl.length) this.emit(n + 1, 'var ' + decl.map(rn).join('; var '));
    f.body.body.forEach(s => this.stmt(s, n + 1)); if (!this.out.length) this.emit(n + 1, 'pass');
    const body = this.out; this.out = save; this.scope = outer;
    return `func(${p.join(', ')}):\n` + body.join('\n');
  }
  isTyped(o) { if (o.type !== 'Identifier') return null; const t = this.scope && this.scope.types.get(o.name); if (t) return t; if (this.scope && (this.scope.vars.has(o.name) || this.scope.params.has(o.name))) return null; return this.globalTypes && this.globalTypes.get(o.name); }
  lhs(e) {
    if (e.type === 'Identifier') return this.ident(e.name);
    if (e.type === 'MemberExpression') {
      const t = this.isTyped(e.object);
      if (!e.computed && (t === 'ctx' || t === 'canvas' || t === 'img')) {
        const p = e.property.name; if (CTX_IGNORE.has(p)) return null;
        return `${this.expr(e.object)}.${CTX_PROPS[p] || p}`;
      }
      if (!e.computed && e.object.type === 'Identifier' && e.object.name === 'A') return rn(e.property.name);
      if (!e.computed) return `${this.expr(e.object)}[${JSON.stringify(e.property.name)}]`;
      return `${this.expr(e.object)}[${this.index(e.property)}]`;
    }
    throw new Error('lhs ' + e.type);
  }
  ident(name) {
    if (name === 'undefined') return 'null';
    if (name === 'Infinity') return 'INF';
    if (name === 'NaN') return 'NAN';
    if (this.funcs.has(name) && !(this.scope && (this.scope.vars.has(name) || this.scope.params.has(name)))) return this.funcs.get(name);
    return rn(name);
  }
  index(e) {
    if (e.type === 'Literal') return typeof e.value === 'number' ? String(Math.trunc(e.value)) : JSON.stringify(e.value);
    if (e.type === 'Identifier' && this.scope.ranges.has(e.name)) return rn(e.name);
    return `_ix(${this.expr(e)})`;
  }
  isStringy(e) {
    if (e.type === 'Literal' && typeof e.value === 'string') return true;
    if (e.type === 'TemplateLiteral') return true;
    if (e.type === 'BinaryExpression' && e.operator === '+') return this.isStringy(e.left) || this.isStringy(e.right);
    return false;
  }
  isNum(e) {
    if (e.type === 'Literal') return typeof e.value === 'number';
    if (e.type === 'UnaryExpression') return e.operator === '-' || e.operator === '+';
    if (e.type === 'BinaryExpression') return ['-', '*', '/', '%', '|', '&', '^', '<<', '>>'].includes(e.operator) || (e.operator === '+' && this.isNum(e.left) && this.isNum(e.right));
    if (e.type === 'CallExpression' && e.callee.type === 'MemberExpression' && e.callee.object.name === 'Math') return true;
    if (e.type === 'CallExpression' && e.callee.type === 'Identifier' && ['hash', 'clamp', 'lerp'].includes(e.callee.name)) return true;
    if (e.type === 'Identifier' && this.scope && this.scope.ranges.has(e.name)) return true;
    if (e.type === 'Identifier' && ['W', 'H', 'FLOOR', 'WALLB', 't', 'cam'].includes(e.name)) return true;
    if (e.type === 'MemberExpression' && !e.computed && e.property.name === 'length') return true;
    return false;
  }
  isBoolish(e) { return (e.type === 'BinaryExpression' && ['<', '>', '<=', '>=', '==', '!=', '===', '!=='].includes(e.operator)) || e.type === 'LogicalExpression' || (e.type === 'UnaryExpression' && e.operator === '!'); }
  arith(e) { const s = this.expr(e); return this.isBoolish(e) ? `_n(${s})` : s; }
  flatPlus(e, acc) { if (e.type === 'BinaryExpression' && e.operator === '+') { this.flatPlus(e.left, acc); this.flatPlus(e.right, acc); } else acc.push(e); return acc; }
  num(v, ctx) { if (ctx && ctx.int && Number.isInteger(v)) return String(v); if (Number.isInteger(v)) return v + '.0'; return String(v); }
  // ------------------------------------------------------------------ expressions
  expr(e, ctx) {
    ctx = ctx || {};
    switch (e.type) {
      case 'Literal':
        if (e.value === null) return 'null';
        if (typeof e.value === 'number') return this.num(e.value, ctx);
        if (typeof e.value === 'boolean') return e.value ? 'true' : 'false';
        return JSON.stringify(e.value);
      case 'Identifier': return this.ident(e.name);
      case 'ArrayExpression': return '[' + e.elements.map(x => this.expr(x)).join(', ') + ']';
      case 'ObjectExpression': return '{' + e.properties.map(p => `${JSON.stringify(p.key.type === 'Identifier' ? p.key.name : String(p.key.value))}: ${p.value.type === 'FunctionExpression' ? this.lambda(p.value, 1) : this.expr(p.value)}`).join(', ') + '}';
      case 'UnaryExpression':
        if (e.operator === '!') return `not ${this.paren(e.argument, { bool: true })}`;
        if (e.operator === '-') return `-${this.paren(e.argument)}`;
        if (e.operator === '+') return `float(${this.expr(e.argument)})`;
        if (e.operator === 'typeof') return `_typeof(${this.expr(e.argument)})`;
        throw new Error('unary ' + e.operator);
      case 'BinaryExpression': {
        const op = e.operator;
        if (op === '+' && this.isStringy(e)) return '(' + this.flatPlus(e, []).map(x => (x.type === 'Literal' && typeof x.value === 'string') ? JSON.stringify(x.value) : `_s(${this.expr(x)})`).join(' + ') + ')';
        if (op === '/') { const r = e.right.type === 'Literal' ? this.num(e.right.value) : `float(${this.arith(e.right)})`; return `(${this.arith(e.left)} / ${r})`; }
        if (op === '%') return `fmod(${this.expr(e.left)}, ${this.expr(e.right)})`;
        if (op === '|' && e.right.type === 'Literal' && e.right.value === 0) return `int(${this.expr(e.left)})`;
        if (op === '|' || op === '&' || op === '^' || op === '<<' || op === '>>' || op === '>>>') return `(int(${this.expr(e.left)}) ${op === '>>>' ? '>>' : op} int(${this.expr(e.right)}))`;
        if (op === '+') {
          if (this.isNum(e.left) || this.isNum(e.right) || this.isBoolish(e.left) || this.isBoolish(e.right)) return `(${this.arith(e.left)} + ${this.arith(e.right)})`;
          return `_add(${this.expr(e.left)}, ${this.expr(e.right)})`;
        }
        if (op === '-' || op === '*') return `(${this.arith(e.left)} ${op} ${this.arith(e.right)})`;
        const m = { '===': '==', '!==': '!=' }[op] || op;
        if (m === '==' || m === '!=') {
          // GDScript errors on String-vs-bool/number comparisons; JS just says false
          const lit = x => x.type === 'Literal' && (typeof x.value === 'string' || typeof x.value === 'boolean');
          if (lit(e.left) || lit(e.right)) return `${m === '!=' ? 'not ' : ''}_eq(${this.expr(e.left)}, ${this.expr(e.right)})`;
        }
        return `(${this.expr(e.left)} ${m} ${this.expr(e.right)})`;
      }
      case 'LogicalExpression':
        if (ctx.bool) return `(${this.expr(e.left, { bool: true })} ${e.operator === '&&' ? 'and' : 'or'} ${this.expr(e.right, { bool: true })})`;
        return e.operator === '||' ? `_or(${this.expr(e.left)}, ${this.expr(e.right)})` : `_and(${this.expr(e.left)}, ${this.expr(e.right)})`;
      case 'ConditionalExpression': return `(${this.expr(e.consequent)} if ${this.expr(e.test, { bool: true })} else ${this.expr(e.alternate)})`;
      case 'MemberExpression': return this.member(e);
      case 'CallExpression': return this.call(e);
      case 'FunctionExpression': return this.lambda(e, 1);
      case 'AssignmentExpression': throw new Error('assignment in expression @' + e.start + ': ' + this.src.slice(e.start, e.end));
      case 'UpdateExpression': throw new Error('update in expression @' + e.start);
      case 'TemplateLiteral': { let s = []; e.quasis.forEach((q, i) => { s.push(JSON.stringify(q.value.cooked)); if (e.expressions[i]) s.push(`_s(${this.expr(e.expressions[i])})`); }); return '(' + s.join(' + ') + ')'; }
      default: throw new Error('expr ' + e.type + ' @' + e.start);
    }
  }
  paren(e, ctx) { const s = this.expr(e, ctx); return /^[\w.\[\]"()]+$/.test(s) ? s : `(${s})`; }
  member(e) {
    const o = e.object;
    if (o.type === 'Identifier' && o.name === 'Math' && !e.computed) {
      const p = e.property.name; if (p === 'PI') return 'PI'; if (p === 'E') return '2.718281828'; throw new Error('Math.' + p);
    }
    if (!e.computed && e.property.name === 'length') return `_len(${this.expr(o)})`;
    const t = this.isTyped(o);
    if (!e.computed && (t === 'ctx' || t === 'canvas' || t === 'img' || t === 'grad')) { const p = e.property.name; return `${this.expr(o)}.${CTX_PROPS[p] || p}`; }
    if (!e.computed && o.type === 'Identifier' && o.name === 'A') { const k = e.property.name; return this.funcs.has('A.' + k) ? this.funcs.get('A.' + k) : this.ident(k); }
    if (!e.computed && o.type === 'Identifier' && this.regs.has(o.name) && this.funcs.has(o.name + '.' + e.property.name)) return this.funcs.get(o.name + '.' + e.property.name);
    if (!e.computed && o.type === 'MemberExpression' && !o.computed && o.object.name === 'A' && this.regs.has(o.property.name) && this.funcs.has(o.property.name + '.' + e.property.name)) return this.funcs.get(o.property.name + '.' + e.property.name);
    if (!e.computed) return `_g(${this.expr(o)}, ${JSON.stringify(e.property.name)})`;
    const pr = e.property;
    if ((pr.type === 'Identifier' && this.scope && this.scope.ranges.has(pr.name)) || (pr.type === 'Literal' && typeof pr.value === 'number')) return `${this.expr(o)}[${this.index(pr)}]`;
    return `_at(${this.expr(o)}, ${this.expr(pr)})`;
  }
  call(e) {
    const c = e.callee; const args = e.arguments.map(a => this.expr(a));
    if (c.type === 'MemberExpression' && !c.computed) {
      const o = c.object, m = c.property.name;
      if (o.type === 'Identifier' && o.name === 'Math') {
        if (m === 'random') return 'randf()';
        const f = MATH[m]; if (!f) throw new Error('Math.' + m);
        if (f.includes('%0')) return f.replace('%0', args[0]).replace('%1', args[1]) + '()';
        if ((m === 'min' || m === 'max') && args.length > 2) return `${m}(${args.join(', ')})`;
        return `${f}(${args.join(', ')})`;
      }
      if (o.type === 'Identifier' && o.name === 'document' && m === 'createElement') return 'Canvas.new()';
      if (o.type === 'Identifier' && o.name === 'Object' && m === 'assign') return `_assign(${args.join(', ')})`;
      if (o.type === 'Identifier' && o.name === 'performance' && m === 'now') return 'float(Time.get_ticks_msec())';
      const t = this.isTyped(o);
      if (t === 'ctx' || t === 'canvas' || t === 'img' || t === 'grad') return `${this.expr(o)}.${m}(${args.join(', ')})`;
      if (m === 'push') return `${this.expr(o)}.append(${args.join(', ')})`;
      if (m === 'indexOf') return `${this.expr(o)}.find(${args.join(', ')})`;
      if (m === 'slice') return `_slice(${this.expr(o)}, ${args.join(', ')})`;
      if (m === 'map' && e.arguments[0].type === 'FunctionExpression') return e.arguments[0].params.length > 1 ? `_mapi(${this.expr(o)}, ${this.lambda(e.arguments[0], 2)})` : `${this.expr(o)}.map(${this.lambda(e.arguments[0], 2)})`;
      if (m === 'toFixed') return `_fixed(${this.expr(o)}, ${args[0]})`;
      // registry / module function call
      const mem = this.member(c);
      if (/^[A-Za-z_][\w]*$/.test(mem) && [...this.funcs.values()].includes(mem)) return `${mem}(${args.join(', ')})`;
      return `${mem}.call(${args.join(', ')})`;
    }
    if (c.type === 'MemberExpression' && c.computed) return `${this.member(c)}.call(${args.join(', ')})`;
    if (c.type === 'Identifier') {
      const s = this.scope;
      if (s && (s.vars.has(c.name) || s.params.has(c.name))) return `${rn(c.name)}.call(${args.join(', ')})`;
      if (this.funcs.has(c.name)) return `${this.funcs.get(c.name)}(${args.join(', ')})`;
      if (c.name === 'parseInt') return `_parse_int(${args.join(', ')})`;
      throw new Error('unknown function ' + c.name);
    }
    return `(${this.expr(c)}).call(${args.join(', ')})`;
  }
}

const RUNTIME = `
func _ready() -> void:
	Canvas.host = self
# ---------------- JS-semantics helpers used by the generated code ----------------
static func _or(a, b): return a if _truthy(a) else b
static func _and(a, b): return b if _truthy(a) else a
static func _truthy(a) -> bool:
	if a == null: return false
	match typeof(a):
		TYPE_BOOL: return a
		TYPE_INT, TYPE_FLOAT: return a != 0 and not is_nan(float(a))
		TYPE_STRING: return a != ""
	return true
static func _g(o, k):
	if o is Dictionary: return o.get(k)
	if o == null: return null
	return o.get(k)
static func _ix(i):
	if typeof(i) == TYPE_FLOAT: return int(i)
	return i
static func _assign(t, a = null, b = null):
	for src in [a, b]:
		if src is Dictionary:
			for k in src: t[k] = src[k]
	return t
static func _parse_int(s, base = 10.0):
	return float(String(s).hex_to_int()) if int(base) == 16 else float(String(s).to_int())
static func _add(a, b):
	if a is String or b is String: return _s(a) + _s(b)
	return _n(a) + _n(b)
static func _n(v):
	if typeof(v) == TYPE_BOOL: return 1 if v else 0
	if v == null: return NAN
	return v
static func _at(o, k):
	if o is Dictionary:
		# JS object keys are strings, so 10 and 10.0 are the same key; writes go through _ix
		if typeof(k) == TYPE_FLOAT and k == floorf(k): return o.get(int(k))
		return o.get(k)
	if o == null: return null
	if o is String:
		var i := int(k); return o[i] if i >= 0 and i < o.length() else null
	var j := int(k)
	if j < 0 or j >= o.size(): return null
	return o[j]
static func _slice(o, a, b = null):
	if o is String: return o.substr(int(a)) if b == null else o.substr(int(a), int(b) - int(a))
	return o.slice(int(a)) if b == null else o.slice(int(a), int(b))
static func _eq(a, b) -> bool:
	if typeof(a) == typeof(b): return a == b
	if (a is float or a is int) and (b is float or b is int): return a == b
	return false
static func _mapi(a, f):
	var r := []
	for i in a.size(): r.append(f.call(a[i], i))
	return r
static func _len(a): return a.length() if a is String else a.size()
static func _s(v) -> String:
	if typeof(v) == TYPE_FLOAT and v == floorf(v) and absf(v) < 1e15: return str(int(v))
	return str(v)
static func _fixed(v, n) -> String: return String.num(float(v), int(n))
static func _typeof(v) -> String:
	match typeof(v):
		TYPE_NIL: return "undefined"
		TYPE_INT, TYPE_FLOAT: return "number"
		TYPE_STRING: return "string"
		TYPE_BOOL: return "boolean"
		TYPE_CALLABLE: return "function"
	return "object"
`;

const [, , inp, outp] = process.argv;
const res = new TX(fs.readFileSync(inp, 'utf8'), {}).run();
fs.writeFileSync(outp, res);
console.log('ok', res.split('\n').length, 'lines');

// A self-contained force-directed graph renderer on <canvas>. No
// external libraries — just a small physics simulation plus pan/zoom
// and node selection. Designed for the tens-to-low-hundreds of nodes a
// typical LAN produces, so an O(n^2) force step is perfectly fine.

class ForceGraph {
  constructor(canvas) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');

    this.nodes = new Map();   // id -> node {id, x, y, vx, vy, fx, fy, data, r}
    this.links = [];          // {sId, tId, packets, bytes}

    this.scale = 1;
    this.offset = { x: 0, y: 0 };   // world->screen translation, CSS px
    this.dpr = window.devicePixelRatio || 1;
    this.centered = false;

    this.alpha = 1;                 // simulation "temperature"
    this.paused = false;
    this.showLabels = true;
    this.selectedId = null;
    this.onSelect = null;           // callback(id|null)

    // physics constants
    this.repulsion = 5200;
    this.springK = 0.025;
    this.springLen = 95;
    this.centerK = 0.018;
    this.damping = 0.82;

    this._pointer = { down: false, dragNode: null, panning: false,
                      lastX: 0, lastY: 0, moved: false };

    this._initPointer();
    this._resize();
    window.addEventListener('resize', () => this._resize());
    requestAnimationFrame((t) => this._frame(t));
  }

  // ---- data ----------------------------------------------------------

  setData(devices, links) {
    const seen = new Set();
    let added = 0;

    for (const d of devices) {
      seen.add(d.id);
      let n = this.nodes.get(d.id);
      if (!n) {
        // place new nodes near the origin with a little spread
        const a = (this.nodes.size * 2.399963);          // golden angle
        const rad = 40 + this.nodes.size * 6;
        n = { id: d.id, x: Math.cos(a) * rad, y: Math.sin(a) * rad,
              vx: 0, vy: 0, fx: null, fy: null };
        this.nodes.set(d.id, n);
        added++;
      }
      n.data = d;
      n.r = ForceGraph.radiusFor(d);
    }

    // drop nodes that vanished (backend normally keeps them, but stay safe)
    for (const id of [...this.nodes.keys()]) {
      if (!seen.has(id)) this.nodes.delete(id);
    }
    if (this.selectedId && !this.nodes.has(this.selectedId)) {
      this.selectedId = null;
      if (this.onSelect) this.onSelect(null);
    }

    this.links = links
      .filter((l) => this.nodes.has(l.source) && this.nodes.has(l.target))
      .map((l) => ({ sId: l.source, tId: l.target, packets: l.packets, bytes: l.bytes }));

    if (added > 0) this.reheat(0.6);
  }

  reheat(a = 0.5) { this.alpha = Math.max(this.alpha, a); }

  neighbors(id) {
    const out = new Set();
    for (const l of this.links) {
      if (l.sId === id) out.add(l.tId);
      else if (l.tId === id) out.add(l.sId);
    }
    return out;
  }

  static radiusFor(d) {
    const total = (d.bytesSent || 0) + (d.bytesRecv || 0);
    return Math.max(7, Math.min(34, 7 + 3.2 * Math.log10(1 + total / 800)));
  }

  static colorFor(d) {
    if (d.isLocalMachine) return '#34d399';
    if (d.isGateway) return '#fbbf24';
    return '#60a5fa';
  }

  // ---- physics -------------------------------------------------------

  _tick() {
    if (this.paused || this.alpha < 0.005) return;
    const arr = [...this.nodes.values()];
    const a = this.alpha;

    // pairwise repulsion
    for (let i = 0; i < arr.length; i++) {
      const p = arr[i];
      for (let j = i + 1; j < arr.length; j++) {
        const q = arr[j];
        let dx = p.x - q.x, dy = p.y - q.y;
        let d2 = dx * dx + dy * dy;
        if (d2 < 0.01) { dx = (Math.random() - 0.5); dy = (Math.random() - 0.5); d2 = 0.25; }
        const d = Math.sqrt(d2);
        const f = (this.repulsion / d2) * a;
        const fx = (dx / d) * f, fy = (dy / d) * f;
        p.vx += fx; p.vy += fy;
        q.vx -= fx; q.vy -= fy;
      }
    }

    // spring attraction along links
    for (const l of this.links) {
      const s = this.nodes.get(l.sId), t = this.nodes.get(l.tId);
      if (!s || !t) continue;
      let dx = t.x - s.x, dy = t.y - s.y;
      const d = Math.sqrt(dx * dx + dy * dy) || 0.01;
      const f = (d - this.springLen) * this.springK * a;
      const fx = (dx / d) * f, fy = (dy / d) * f;
      s.vx += fx; s.vy += fy;
      t.vx -= fx; t.vy -= fy;
    }

    // gentle pull toward the origin + integrate
    for (const n of arr) {
      if (n.fx !== null) { n.x = n.fx; n.y = n.fy; n.vx = n.vy = 0; continue; }
      n.vx += (-n.x) * this.centerK * a;
      n.vy += (-n.y) * this.centerK * a;
      n.vx *= this.damping;
      n.vy *= this.damping;
      n.x += n.vx;
      n.y += n.vy;
    }

    this.alpha *= 0.985;  // cool down
  }

  // ---- rendering -----------------------------------------------------

  _frame() {
    this._tick();
    this._draw();
    requestAnimationFrame(() => this._frame());
  }

  _draw() {
    const ctx = this.ctx;
    const W = this.canvas.width, H = this.canvas.height;

    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.clearRect(0, 0, W, H);
    ctx.fillStyle = '#0b1020';
    ctx.fillRect(0, 0, W, H);

    // world -> device-pixel transform
    const s = this.scale * this.dpr;
    ctx.setTransform(s, 0, 0, s, this.offset.x * this.dpr, this.offset.y * this.dpr);

    const sel = this.selectedId;
    const nb = sel ? this.neighbors(sel) : null;

    // links
    for (const l of this.links) {
      const a = this.nodes.get(l.sId), b = this.nodes.get(l.tId);
      if (!a || !b) continue;
      const hot = sel && (l.sId === sel || l.tId === sel);
      ctx.beginPath();
      ctx.moveTo(a.x, a.y);
      ctx.lineTo(b.x, b.y);
      ctx.lineWidth = Math.max(0.6, Math.min(6, 0.6 + Math.log10(1 + l.bytes / 1500))) / this.scale;
      ctx.strokeStyle = hot ? 'rgba(96,165,250,0.85)' : 'rgba(120,140,175,0.18)';
      ctx.stroke();
    }

    // nodes
    for (const n of this.nodes.values()) {
      const d = n.data;
      const color = ForceGraph.colorFor(d);
      const dim = sel && n.id !== sel && !(nb && nb.has(n.id));

      ctx.globalAlpha = dim ? 0.35 : 1;
      ctx.beginPath();
      ctx.arc(n.x, n.y, n.r, 0, Math.PI * 2);
      ctx.fillStyle = color;
      ctx.fill();

      if (n.id === sel) {
        ctx.lineWidth = 3 / this.scale;
        ctx.strokeStyle = '#ffffff';
        ctx.stroke();
      } else {
        ctx.lineWidth = 1.5 / this.scale;
        ctx.strokeStyle = 'rgba(0,0,0,0.35)';
        ctx.stroke();
      }
      ctx.globalAlpha = 1;

      if (this.showLabels && this.scale > 0.45 && !dim) {
        const label = ForceGraph.labelFor(d);
        ctx.font = `${12 / this.scale}px ui-monospace, Menlo, monospace`;
        ctx.textAlign = 'center';
        ctx.textBaseline = 'top';
        ctx.fillStyle = 'rgba(230,236,245,0.92)';
        ctx.fillText(label, n.x, n.y + n.r + 3 / this.scale);
      }
    }
    ctx.setTransform(1, 0, 0, 1, 0, 0);
  }

  static labelFor(d) {
    if (d.ipv4 && d.ipv4.length) return d.ipv4[0];
    if (d.vendor) return d.vendor;
    if (d.ipv6 && d.ipv6.length) return d.ipv6[0];
    return d.mac;
  }

  // ---- interaction ---------------------------------------------------

  _resize() {
    this.dpr = window.devicePixelRatio || 1;
    const rect = this.canvas.getBoundingClientRect();
    this.canvas.width = Math.max(1, Math.round(rect.width * this.dpr));
    this.canvas.height = Math.max(1, Math.round(rect.height * this.dpr));
    if (!this.centered) {
      this.offset.x = rect.width / 2;
      this.offset.y = rect.height / 2;
      this.centered = true;
    }
  }

  _toWorld(cx, cy) {
    return { x: (cx - this.offset.x) / this.scale, y: (cy - this.offset.y) / this.scale };
  }

  _hitTest(cx, cy) {
    const w = this._toWorld(cx, cy);
    let best = null, bestD = Infinity;
    for (const n of this.nodes.values()) {
      const dx = n.x - w.x, dy = n.y - w.y;
      const d = Math.sqrt(dx * dx + dy * dy);
      if (d <= n.r + 4 / this.scale && d < bestD) { best = n; bestD = d; }
    }
    return best;
  }

  _initPointer() {
    const c = this.canvas;
    const pos = (e) => {
      const r = c.getBoundingClientRect();
      return { x: e.clientX - r.left, y: e.clientY - r.top };
    };

    c.addEventListener('pointerdown', (e) => {
      const p = pos(e);
      const node = this._hitTest(p.x, p.y);
      this._pointer = { down: true, moved: false, lastX: p.x, lastY: p.y,
                        dragNode: node, panning: !node };
      if (node) { node.fx = node.x; node.fy = node.y; }
      c.setPointerCapture(e.pointerId);
      c.classList.toggle('dragging', !node);
    });

    c.addEventListener('pointermove', (e) => {
      if (!this._pointer.down) return;
      const p = pos(e);
      const dx = p.x - this._pointer.lastX, dy = p.y - this._pointer.lastY;
      if (Math.abs(dx) + Math.abs(dy) > 2) this._pointer.moved = true;
      this._pointer.lastX = p.x; this._pointer.lastY = p.y;

      if (this._pointer.dragNode) {
        const w = this._toWorld(p.x, p.y);
        this._pointer.dragNode.fx = w.x;
        this._pointer.dragNode.fy = w.y;
        this.reheat(0.3);
      } else if (this._pointer.panning) {
        this.offset.x += dx;
        this.offset.y += dy;
      }
    });

    const end = (e) => {
      const wasClick = !this._pointer.moved;
      if (this._pointer.dragNode) {
        const node = this._pointer.dragNode;
        node.fx = null; node.fy = null;             // release pin, keep position
        if (wasClick) this._select(node.id);
      } else if (wasClick) {
        this._select(null);                          // click empty -> deselect
      }
      this._pointer.down = false;
      this._pointer.dragNode = null;
      this._pointer.panning = false;
      c.classList.remove('dragging');
      if (e.pointerId !== undefined && c.hasPointerCapture(e.pointerId))
        c.releasePointerCapture(e.pointerId);
    };
    c.addEventListener('pointerup', end);
    c.addEventListener('pointercancel', end);

    c.addEventListener('wheel', (e) => {
      e.preventDefault();
      const p = pos(e);
      const factor = Math.exp(-e.deltaY * 0.0012);
      const newScale = Math.min(4, Math.max(0.2, this.scale * factor));
      const k = newScale / this.scale;
      // keep the point under the cursor fixed
      this.offset.x = p.x - (p.x - this.offset.x) * k;
      this.offset.y = p.y - (p.y - this.offset.y) * k;
      this.scale = newScale;
    }, { passive: false });
  }

  _select(id) {
    this.selectedId = id;
    if (this.onSelect) this.onSelect(id);
  }

  selectExternal(id) {     // selection driven from the sidebar
    this._select(id);
    const n = this.nodes.get(id);
    if (n) this.reheat(0.15);
  }

  resetLayout() {
    let i = 0;
    for (const n of this.nodes.values()) {
      const a = i * 2.399963, rad = 40 + i * 6;
      n.x = Math.cos(a) * rad; n.y = Math.sin(a) * rad;
      n.vx = n.vy = 0; n.fx = n.fy = null;
      i++;
    }
    this.alpha = 1;
  }
}

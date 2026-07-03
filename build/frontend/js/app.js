// Application glue: poll the backend, push data into the graph, and keep
// the stats bar, details panel and packet feed in sync.

(function () {
  const $ = (id) => document.getElementById(id);

  const canvas = $('graph');
  const graph = new ForceGraph(canvas);

  let pollTimer = null;
  let intervalMs = parseInt($('interval').value, 10);
  let serverNow = 0;                 // latest server clock (epoch seconds)
  const deviceById = new Map();      // id -> device record from last snapshot

  // ---- formatting helpers -------------------------------------------

  function humanBytes(n) {
    if (n < 1024) return n + ' B';
    const u = ['KB', 'MB', 'GB', 'TB'];
    let v = n / 1024, i = 0;
    while (v >= 1024 && i < u.length - 1) { v /= 1024; i++; }
    return v.toFixed(v < 10 ? 1 : 0) + ' ' + u[i];
  }

  function humanCount(n) {
    if (n < 1000) return String(n);
    if (n < 1e6) return (n / 1e3).toFixed(1) + 'k';
    return (n / 1e6).toFixed(1) + 'M';
  }

  function ago(ts) {
    if (!ts) return '—';
    const s = Math.max(0, serverNow - ts);
    if (s < 1) return 'just now';
    if (s < 60) return Math.floor(s) + 's ago';
    if (s < 3600) return Math.floor(s / 60) + 'm ago';
    return Math.floor(s / 3600) + 'h ago';
  }

  function esc(s) {
    return String(s).replace(/[&<>"]/g, (c) =>
      ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
  }

  function roleOf(d) {
    if (d.isLocalMachine) return { cls: 'role-self', text: 'this machine' };
    if (d.isGateway) return { cls: 'role-gw', text: 'gateway' };
    return { cls: 'role-dev', text: 'device' };
  }

  // ---- rendering -----------------------------------------------------

  function renderStats(snap) {
    $('m-iface').textContent = snap.meta.interface || '—';
    $('m-gateway').textContent = snap.meta.gateway || '—';
    $('m-subnet').textContent = snap.meta.subnet || '—';
    const capEl = $('m-capture');
    if (snap.meta.captureAlive) {
      capEl.textContent = 'alive';
      capEl.style.color = 'var(--ok)';
    } else {
      capEl.textContent = 'dead';
      capEl.style.color = 'var(--danger)';
    }
    $('s-devices').textContent = snap.stats.deviceCount;
    $('s-links').textContent = snap.stats.linkCount;
    $('s-packets').textContent = humanCount(snap.stats.totalPackets);
    $('s-bytes').textContent = humanBytes(snap.stats.totalBytes);
  }

  function renderFeed(packets) {
    const feed = $('feed');
    const rows = packets.slice(0, 80).map((p) => {
      const src = p.srcIp || p.srcMac || '?';
      const dst = p.dstIp || p.dstMac || '?';
      const sp = p.srcPort ? ':' + p.srcPort : '';
      const dp = p.dstPort ? ':' + p.dstPort : '';
      return `<div class="pkt">
        <span class="proto proto-${esc(p.proto)}">${esc(p.proto)}</span>
        <span class="ep">${esc(src)}${sp} → ${esc(dst)}${dp}</span>
        <span class="len">${p.length}B</span>
      </div>`;
    });
    feed.innerHTML = rows.join('') || '<div class="pkt"><span class="ep">no packets yet…</span></div>';
  }

  function renderDetails(id) {
    const body = $('details-body');
    if (!id || !deviceById.has(id)) {
      body.className = 'panel-body empty';
      body.textContent = 'Select a device to see details.';
      return;
    }
    const d = deviceById.get(id);
    const role = roleOf(d);
    const title = (d.ipv4[0]) || d.vendor || (d.ipv6[0]) || d.mac;

    const nbIds = [...graph.neighbors(id)];
    const nbHtml = nbIds.length
      ? nbIds.map((nid) => {
          const nd = deviceById.get(nid);
          const lbl = nd ? (nd.ipv4[0] || nd.vendor || nd.mac) : nid;
          return `<span class="nb" data-id="${esc(nid)}">${esc(lbl)}</span>`;
        }).join('')
      : '<span style="color:var(--text-dim)">none observed</span>';

    body.className = 'panel-body';
    body.innerHTML = `
      <div class="dev-title">
        ${esc(title)}
        <span class="dev-role ${role.cls}">${role.text}</span>
      </div>
      <div class="kv">
        <span class="key">MAC</span>     <span class="val mono">${esc(d.mac)}</span>
        <span class="key">Vendor</span>  <span class="val">${esc(d.vendor || 'unknown')}</span>
        <span class="key">IPv4</span>    <span class="val mono">${d.ipv4.length ? d.ipv4.map(esc).join('<br>') : '—'}</span>
        ${d.ipv6.length ? `<span class="key">IPv6</span><span class="val mono">${d.ipv6.map(esc).join('<br>')}</span>` : ''}
        <span class="key">Packets</span> <span class="val">▲ ${humanCount(d.packetsSent)} sent · ▼ ${humanCount(d.packetsRecv)} recv</span>
        <span class="key">Traffic</span> <span class="val">▲ ${humanBytes(d.bytesSent)} · ▼ ${humanBytes(d.bytesRecv)}</span>
        <span class="key">First seen</span><span class="val">${ago(d.firstSeen)}</span>
        <span class="key">Last seen</span> <span class="val">${ago(d.lastSeen)}</span>
      </div>
      <div class="neighbors">
        <div class="key" style="color:var(--text-dim);margin-bottom:4px">Talks to (${nbIds.length})</div>
        ${nbHtml}
      </div>`;

    body.querySelectorAll('.nb').forEach((el) => {
      el.addEventListener('click', () => graph.selectExternal(el.dataset.id));
    });
  }

  // ---- polling -------------------------------------------------------

  async function poll() {
    try {
      const snap = await NetVizApi.snapshot();
      serverNow = snap.meta.now || 0;
      deviceById.clear();
      for (const d of snap.devices) deviceById.set(d.id, d);

      graph.setData(snap.devices, snap.links);
      renderStats(snap);
      renderFeed(snap.packets);
      renderDetails(graph.selectedId);

      setStatus(true, `live · updated ${new Date().toLocaleTimeString()}`);
    } catch (err) {
      setStatus(false, 'backend unreachable');
    }
  }

  function setStatus(ok, text) {
    const el = $('status');
    el.textContent = text;
    el.className = 'status ' + (ok ? 'status-ok' : 'status-bad');
  }

  function startPolling() {
    if (pollTimer) clearInterval(pollTimer);
    poll();
    pollTimer = setInterval(poll, intervalMs);
  }

  // ---- controls ------------------------------------------------------

  graph.onSelect = (id) => renderDetails(id);

  $('interval').addEventListener('change', (e) => {
    intervalMs = parseInt(e.target.value, 10);
    startPolling();
  });

  $('showLabels').addEventListener('change', (e) => {
    graph.showLabels = e.target.checked;
  });

  $('pause').addEventListener('click', () => {
    graph.paused = !graph.paused;
    const b = $('pause');
    b.textContent = graph.paused ? 'Resume' : 'Pause';
    b.classList.toggle('active', graph.paused);
    if (!graph.paused) graph.reheat(0.3);
  });

  $('relayout').addEventListener('click', () => graph.resetLayout());

  startPolling();
})();

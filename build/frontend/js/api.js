// Thin wrapper around the backend's JSON endpoint.
const NetVizApi = {
  async snapshot() {
    const res = await fetch('api/snapshot', { cache: 'no-store' });
    if (!res.ok) throw new Error('HTTP ' + res.status);
    return res.json();
  },
};

const API_BASE_URL = import.meta.env.VITE_API_BASE_URL || 'http://localhost:8080';
const TOKEN_KEY = 'blobstore-api-token';

// Only needed if the gateway runs with REST_AUTH_TOKEN. Kept for this tab only.
export const getToken = () => sessionStorage.getItem(TOKEN_KEY) || '';
export const setToken = (token) => sessionStorage.setItem(TOKEN_KEY, token);

async function call(path, options = {}) {
  const headers = { ...options.headers };
  if (getToken()) headers.Authorization = `Bearer ${getToken()}`;
  const response = await fetch(`${API_BASE_URL}${path}`, { ...options, headers });
  if (!response.ok) {
    const body = await response.json().catch(() => ({}));
    throw new Error(body.error || body.message || `Request failed: ${response.statusText}`);
  }
  return response;
}

const json = async (path, options) => (await call(path, options)).json();
const name = encodeURIComponent;

export const api = {
  getStats: () => json('/stats'),
  // body: a File/Blob (sent byte for byte) or a string
  uploadFile: (filename, body) => json(`/files/${name(filename)}`, {
    method: 'PUT',
    headers: { 'Content-Type': 'application/octet-stream' },
    body,
  }),
  downloadFile: async (filename) => (await call(`/files/${name(filename)}`)).blob(),
  getMetadata: (filename) => json(`/metadata/${name(filename)}`),
  getNodes: () => json('/cluster/nodes'),
  recoverNode: (node) => json(`/recover/${name(node)}`, { method: 'POST' }),
  resetCluster: () => json('/cluster/reset', { method: 'POST' }),
};

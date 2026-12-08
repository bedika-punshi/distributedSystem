const API_BASE_URL = 'http://localhost:8080'; // flask is running on this port 

export const api = {
  async getStats() {
    const response = await fetch(`${API_BASE_URL}/stats`);
    if (!response.ok) {
      throw new Error(`Failed to fetch stats: ${response.statusText}`);
    }
    return response.json();
  },

  async uploadFile(filename, content) {
    const response = await fetch(`${API_BASE_URL}/upload`, {// calling flask
      method: 'POST',// sending data to main
      headers: {
        'Content-Type': 'application/json',// data : json format 
      },
      body: JSON.stringify({ filename, content }),// js obeject -> string conversion
    });
    if (!response.ok) {
      const errData = await response.json().catch(() => ({}));
      throw new Error(errData.error || errData.message || `Upload failed: ${response.statusText}`);
    }
    return response.json();
  },

  async downloadFile(filename) {
    const response = await fetch(`${API_BASE_URL}/download/${encodeURIComponent(filename)}`);
    if (!response.ok) {
      const errData = await response.json().catch(() => ({}));
      throw new Error(errData.error || errData.message || `Download failed: ${response.statusText}`);
    }
    return response.json();
  },

  async getMetadata(filename) {
    const response = await fetch(`${API_BASE_URL}/metadata/${encodeURIComponent(filename)}`);
    if (!response.ok) {
      const errData = await response.json().catch(() => ({}));
      throw new Error(errData.error || errData.message || `Metadata fetch failed: ${response.statusText}`);
    }
    return response.json();
  },

  async recoverNode(nodeName) {
    const response = await fetch(`${API_BASE_URL}/recover/${encodeURIComponent(nodeName)}`, {
      method: 'POST',
    });
    if (!response.ok) {
      const errData = await response.json().catch(() => ({}));
      throw new Error(errData.error || errData.message || `Recovery failed: ${response.statusText}`);
    }
    return response.json();
  },

  async getNodes() {
    const response = await fetch(`${API_BASE_URL}/nodes`);
    if (!response.ok) {
      throw new Error(`Failed to fetch node statuses: ${response.statusText}`);
    }
    return response.json();
  },

  async resetCluster() {
    const response = await fetch(`${API_BASE_URL}/cluster/reset`, {
      method: 'POST',
    });
    if (!response.ok) {
      const errData = await response.json().catch(() => ({}));
      throw new Error(errData.error || errData.message || `Reset failed: ${response.statusText}`);
    }
    return response.json();
  }
};

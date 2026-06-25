import React, { useState } from 'react';
import { api } from '../services/api';

export default function DownloadPage() {
  const [filename, setFilename] = useState('');
  const [downloading, setDownloading] = useState(false);
  const [content, setContent] = useState(null);
  const [error, setError] = useState(null);

  const handleDownload = async (e) => {
    e.preventDefault();
    if (!filename.trim()) return;

    setDownloading(true);
    setError(null);
    setContent(null);

    try {
      const response = await api.downloadFile(filename);
      setContent(response.content || '');
    } catch (err) {
      setError(err.message || 'Failed to download file. It may not exist in the cluster.');
    } finally {
      setDownloading(false);
    }
  };

  const handleSaveToDisk = () => {
    if (content === null) return;
    const blob = new Blob([content], { type: 'text/plain;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    link.href = url;
    link.setAttribute('download', filename);
    document.body.appendChild(link);
    link.click();
    document.body.removeChild(link);
    URL.revokeObjectURL(url);
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '32px', maxWidth: '800px' }}>
      <div>
        <h1 className="header-title">Retrieve Blob</h1>
        <p className="header-subtitle">Retrieve file content from the cluster. The system automatically performs failover routing and cache checks.</p>
      </div>

      <div className="card">
        <form onSubmit={handleDownload} style={{ display: 'flex', flexDirection: 'column', gap: '20px' }}>
          
          <div className="form-group">
            <label className="form-label" htmlFor="dl-filename">Enter Filename</label>
            <div style={{ display: 'flex', gap: '12px' }}>
              <input 
                id="dl-filename"
                type="text" 
                className="form-input" 
                style={{ flexGrow: 1 }}
                placeholder="e.g. data.txt"
                value={filename} 
                onChange={(e) => setFilename(e.target.value)} 
                required
              />
              <button 
                type="submit" 
                className="btn btn-primary"
                disabled={downloading || !filename.trim()}
              >
                {downloading ? (
                  <>
                    <div className="loader-spinner" style={{ width: '16px', height: '16px', borderWidth: '2px' }}></div>
                    <span>Fetching...</span>
                  </>
                ) : (
                  'Download'
                )}
              </button>
            </div>
          </div>

          {error && (
            <div className="alert alert-error">
              <span>⚠️</span>
              <span>{error}</span>
            </div>
          )}

        </form>
      </div>

      {content !== null && (
        <div className="card" style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
          <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', borderBottom: '1px solid var(--border-color)', paddingBottom: '12px' }}>
            <h2 style={{ fontSize: '18px' }}>File Content: {filename}</h2>
            <button className="btn btn-secondary" onClick={handleSaveToDisk} style={{ padding: '8px 16px', fontSize: '13px' }}>
              💾 Save to Disk
            </button>
          </div>
          
          <div className="code-container" style={{ maxHeight: '400px' }}>
            {content === '' ? (
              <span style={{ color: 'var(--text-muted)', fontStyle: 'italic' }}>[File is empty]</span>
            ) : (
              content
            )}
          </div>
        </div>
      )}
    </div>
  );
}

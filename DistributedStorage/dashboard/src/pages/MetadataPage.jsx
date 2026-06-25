import React, { useState } from 'react';
import { api } from '../services/api';

export default function MetadataPage() {
  const [filename, setFilename] = useState('');
  const [loading, setLoading] = useState(false);
  const [metadata, setMetadata] = useState(null);
  const [error, setError] = useState(null);

  const handleQuery = async (e) => {
    e.preventDefault();
    if (!filename.trim()) return;

    setLoading(true);
    setError(null);
    setMetadata(null);

    try {
      const data = await api.getMetadata(filename);
      setMetadata(data);
    } catch (err) {
      setError(err.message || 'File metadata not found. The file may not exist.');
    } finally {
      setLoading(false);
    }
  };

  const formatBytes = (bytes) => {
    if (bytes === 0 || bytes === undefined || bytes === null) return '0 B';
    const k = 1024;
    const sizes = ['B', 'KB', 'MB', 'GB'];
    const i = Math.floor(Math.log(bytes) / Math.log(k));
    return parseFloat((bytes / Math.pow(k, i)).toFixed(2)) + ' ' + sizes[i];
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '32px' }}>
      <div>
        <h1 className="header-title">Metadata Registry</h1>
        <p className="header-subtitle">Inspect storage mapping, checksums, and replication locations for specific blobs.</p>
      </div>

      <div className="card" style={{ maxWidth: '800px' }}>
        <form onSubmit={handleQuery} style={{ display: 'flex', flexDirection: 'column', gap: '20px' }}>
          <div className="form-group">
            <label className="form-label" htmlFor="meta-filename">Enter Filename</label>
            <div style={{ display: 'flex', gap: '12px' }}>
              <input 
                id="meta-filename"
                type="text" 
                className="form-input" 
                style={{ flexGrow: 1 }}
                placeholder="e.g. hello.txt"
                value={filename} 
                onChange={(e) => setFilename(e.target.value)} 
                required
              />
              <button 
                type="submit" 
                className="btn btn-primary"
                disabled={loading || !filename.trim()}
              >
                {loading ? (
                  <>
                    <div className="loader-spinner" style={{ width: '16px', height: '16px', borderWidth: '2px' }}></div>
                    <span>Querying...</span>
                  </>
                ) : (
                  'Query Registry'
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

      {metadata && (
        <div style={{ display: 'flex', flexDirection: 'column', gap: '32px' }}>
          {/* Metadata attributes card */}
          <div className="card">
            <h2 style={{ fontSize: '18px', borderBottom: '1px solid var(--border-color)', paddingBottom: '12px', marginBottom: '16px' }}>
              File Details: {metadata.filename}
            </h2>
            
            <div className="table-wrapper">
              <table className="data-table">
                <thead>
                  <tr>
                    <th>Attribute</th>
                    <th>Value</th>
                  </tr>
                </thead>
                <tbody>
                  <tr>
                    <td style={{ color: 'var(--text-secondary)' }}>Size</td>
                    <td style={{ fontFamily: 'var(--mono)', fontWeight: '600' }}>{formatBytes(metadata.size)} ({metadata.size} bytes)</td>
                  </tr>
                  <tr>
                    <td style={{ color: 'var(--text-secondary)' }}>MD5 Checksum</td>
                    <td style={{ fontFamily: 'var(--mono)', color: 'var(--accent-cyan)' }}>{metadata.checksum}</td>
                  </tr>
                  <tr>
                    <td style={{ color: 'var(--text-secondary)' }}>Replicated Timestamp</td>
                    <td>{metadata.timestamp}</td>
                  </tr>
                  <tr>
                    <td style={{ color: 'var(--text-secondary)' }}>Chunk Count</td>
                    <td style={{ fontFamily: 'var(--mono)' }}>{metadata.chunks}</td>
                  </tr>
                  <tr>
                    <td style={{ color: 'var(--text-secondary)' }}>Replica Nodes</td>
                    <td>
                      <div className="replica-badge-container">
                        {['Node1', 'Node2', 'Node3'].map(node => {
                          const isActive = metadata.replicas.includes(node);
                          return (
                            <span 
                              key={node} 
                              className={`replica-badge ${isActive ? 'active' : ''}`}
                            >
                              {node} {isActive ? '●' : '○'}
                            </span>
                          );
                        })}
                      </div>
                    </td>
                  </tr>
                </tbody>
              </table>
            </div>
          </div>

          {/* Chunk topology card */}
          <div className="card">
            <h2 style={{ fontSize: '18px', borderBottom: '1px solid var(--border-color)', paddingBottom: '12px', marginBottom: '16px' }}>
              Replica Topology Map
            </h2>
            <p style={{ color: 'var(--text-secondary)', fontSize: '14px', marginBottom: '20px' }}>
              Detailed chunk layout illustrating replica locations on physical cluster storage nodes.
            </p>

            <div className="table-wrapper">
              <table className="data-table">
                <thead>
                  <tr>
                    <th>Chunk Identifier</th>
                    <th style={{ textAlign: 'center' }}>Node1</th>
                    <th style={{ textAlign: 'center' }}>Node2</th>
                    <th style={{ textAlign: 'center' }}>Node3</th>
                  </tr>
                </thead>
                <tbody>
                  {metadata.chunk_ids.map((chunkId, index) => (
                    <tr key={chunkId}>
                      <td style={{ fontFamily: 'var(--mono)', fontSize: '13px' }}>
                        <span style={{ color: 'var(--accent-blue)', marginRight: '8px' }}>[{index}]</span>
                        {chunkId}
                      </td>
                      {['Node1', 'Node2', 'Node3'].map(node => {
                        const isReplicated = metadata.replicas.includes(node);
                        return (
                          <td key={node} style={{ textAlign: 'center' }}>
                            {isReplicated ? (
                              <div style={{ display: 'inline-flex', alignItems: 'center', justifyContent: 'center' }}>
                                <span className="chunk-block" style={{ width: '24px', height: '24px', fontSize: '10px' }}>
                                  {index}
                                </span>
                              </div>
                            ) : (
                              <span style={{ color: 'var(--text-muted)' }}>—</span>
                            )}
                          </td>
                        );
                      })}
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </div>
        </div>
      )}
    </div>
  );
}

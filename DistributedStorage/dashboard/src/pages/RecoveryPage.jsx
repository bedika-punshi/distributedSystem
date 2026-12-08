import React, { useState, useEffect } from 'react';
import { api } from '../services/api';

export default function RecoveryPage() {
  const [selectedNode, setSelectedNode] = useState('');
  const [recovering, setRecovering] = useState(false);
  const [result, setResult] = useState(null); // { success: boolean, message: string }
  const [nodes, setNodes] = useState([]);

  const fetchNodeStatus = async () => {
    try {
      const list = await api.getNodes();
      setNodes(list);
      setSelectedNode((current) => current || list[0]?.name || '');
    } catch (err) {
      console.error('Failed to fetch node statuses:', err);
    }
  };

  useEffect(() => {
    fetchNodeStatus();
    const interval = setInterval(fetchNodeStatus, 2000);
    return () => clearInterval(interval);
  }, []);

  const handleRecover = async (e) => {
    e.preventDefault();
    setRecovering(true);
    setResult(null);

    try {
      const response = await api.recoverNode(selectedNode);
      setResult({
        success: response.success,
        message: response.message || `${selectedNode} recovery process completed successfully.`
      });
      // Refresh node status immediately after recovery
      await fetchNodeStatus();
    } catch (err) {
      setResult({
        success: false,
        message: err.message || `Failed to initiate recovery for ${selectedNode}.`
      });
    } finally {
      setRecovering(false);
    }
  };

  const badge = { UP: 'badge-active', SUSPECT: 'badge-failed', DOWN: 'badge-failed' };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '32px' }}>
      <div>
        <h1 className="header-title">Self-Healing & Node Recovery</h1>
        <p className="header-subtitle">Nodes that return after a failure are recovered automatically. You can also start a recovery by hand.</p>
      </div>

      <div className="grid-cols-2">
        {/* Trigger form card */}
        <div className="card" style={{ display: 'flex', flexDirection: 'column', justifycontent: 'space-between' }}>
          <form onSubmit={handleRecover} style={{ display: 'flex', flexDirection: 'column', gap: '24px' }}>
            <h2 style={{ fontSize: '18px', borderBottom: '1px solid var(--border-color)', paddingBottom: '12px' }}>
              Initiate Node Sync
            </h2>

            <div className="form-group">
              <label className="form-label" htmlFor="node-select">Target Storage Node</label>
              <select 
                id="node-select"
                className="form-select"
                value={selectedNode}
                onChange={(e) => setSelectedNode(e.target.value)}
              >
                {nodes.map(node => <option key={node.name} value={node.name}>{node.name}</option>)}
              </select>
            </div>

            {result && (
              <div className={`alert ${result.success ? 'alert-success' : 'alert-error'}`}>
                <span>{result.success ? '✓' : '⚠️'}</span>
                <span>{result.message}</span>
              </div>
            )}

            <div style={{ display: 'flex', justifyContent: 'flex-end' }}>
              <button 
                type="submit" 
                className="btn btn-success" 
                disabled={recovering || !selectedNode}
                style={{ width: '100%' }}
              >
                {recovering ? (
                  <>
                    <div className="loader-spinner" style={{ width: '16px', height: '16px', borderWidth: '2px', borderTopColor: '#fff' }}></div>
                    <span>Recovering & Synchronizing...</span>
                  </>
                ) : (
                  `Recover ${selectedNode}`
                )}
              </button>
            </div>
          </form>
        </div>

        {/* Informative node card */}
        <div className="card" style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
          <h2 style={{ fontSize: '18px', borderBottom: '1px solid var(--border-color)', paddingBottom: '12px' }}>
            Recovery Engine Behavior
          </h2>
          <div style={{ fontSize: '14px', lineHeight: '1.6', color: 'var(--text-secondary)', display: 'flex', flexDirection: 'column', gap: '12px' }}>
            <p>
              A recovery, automatic or manual, does the following:
            </p>
            <ol style={{ paddingLeft: '20px', display: 'flex', flexDirection: 'column', gap: '8px' }}>
              <li>
                Lists the chunks the node really has on disk.
              </li>
              <li>
                Applies deletes the node missed and removes orphaned chunks.
              </li>
              <li>
                Copies every missing chunk from an intact replica on another node.
              </li>
              <li>
                Verifies the SHA-256 of each copied chunk before it is stored.
              </li>
            </ol>
          </div>
        </div>
      </div>

      {/* Nodes Status Cards layout */}
      <div>
        <h2 style={{ fontSize: '18px', marginBottom: '16px' }}>Cluster Topography</h2>
        <div className="nodes-layout">
          {nodes.map(node => {
            return (
              <div key={node.name} className="node-card" style={{ borderLeft: selectedNode === node.name ? '3px solid var(--accent-cyan)' : '1px solid var(--border-color)' }}>
                <div className="node-header">
                  <span className="node-name">{node.name}</span>
                  <span className={`badge ${badge[node.state]}`}>
                    {node.recovering && node.state !== 'DOWN' ? 'RECOVERING' : node.draining ? 'DRAINING' : node.state}
                  </span>
                </div>
                <div className="node-body">
                  <p style={{ color: 'var(--text-secondary)' }}>
                    {node.address}<br />
                    {node.chunks} chunks, {node.missed_heartbeats} missed heartbeats
                    {node.last_recovery_ms >= 0 && (
                      <><br />Last recovery: {node.last_recovery_chunks} chunks in {node.last_recovery_ms} ms</>
                    )}
                  </p>
                  <button 
                    className="btn btn-secondary" 
                    style={{ width: '100%', padding: '8px 12px', fontSize: '13px', marginTop: '8px' }}
                    onClick={() => {
                      setSelectedNode(node.name);
                      setResult(null);
                    }}
                  >
                    Select
                  </button>
                </div>
              </div>
            );
          })}
        </div>
      </div>
    </div>
  );
}

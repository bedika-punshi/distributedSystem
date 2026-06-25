import React, { useState, useEffect } from 'react';
import { api } from '../services/api';

export default function RecoveryPage() {
  const [selectedNode, setSelectedNode] = useState('Node1');
  const [recovering, setRecovering] = useState(false);
  const [result, setResult] = useState(null); // { success: boolean, message: string }
  const [nodeStatus, setNodeStatus] = useState({ Node1: true, Node2: true, Node3: true });

  const fetchNodeStatus = async () => {
    try {
      const status = await api.getNodes();
      setNodeStatus(status);
    } catch (err) {
      console.error('Failed to fetch node statuses:', err);
    }
  };

  useEffect(() => {
    fetchNodeStatus();
    // Poll node status every 5 seconds
    const interval = setInterval(fetchNodeStatus, 5000);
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

  const nodes = [
    { name: 'Node1', desc: 'Primary storage slice. Hosts replicated file blocks and coordinates local directories.' },
    { name: 'Node2', desc: 'Secondary storage slice. Replicates chunks and supports failover file requests.' },
    { name: 'Node3', desc: 'Tertiary storage slice. Replicates chunks and protects against multi-node downtime.' },
  ];

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '32px' }}>
      <div>
        <h1 className="header-title">Self-Healing & Node Recovery</h1>
        <p className="header-subtitle">Manually trigger cluster recovery to synchronize missing chunks and verify replica consistency.</p>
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
                <option value="Node1">Node1 (Primary Node)</option>
                <option value="Node2">Node2 (Secondary Node)</option>
                <option value="Node3">Node3 (Tertiary Node)</option>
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
                disabled={recovering}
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
              When a recovery is triggered, the Coordinator performs the following operations:
            </p>
            <ol style={{ paddingLeft: '20px', display: 'flex', flexDirection: 'column', gap: '8px' }}>
              <li>
                Scans all file metadata records inside the cluster registry.
              </li>
              <li>
                Checks if the target node is missing any chunks of active files.
              </li>
              <li>
                If a chunk is missing on the target node but resides on healthy replicas, it copies the chunk across the private cluster network.
              </li>
              <li>
                Verifies MD5 checksums post-copy to guarantee data integrity.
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
            const isAlive = nodeStatus[node.name] !== false; // Default to true if status is undefined
            return (
              <div key={node.name} className="node-card" style={{ borderLeft: selectedNode === node.name ? '3px solid var(--accent-cyan)' : '1px solid var(--border-color)' }}>
                <div className="node-header">
                  <span className="node-name">{node.name}</span>
                  <span className={`badge ${isAlive ? 'badge-active' : 'badge-failed'}`}>
                    {isAlive ? '🟢 ACTIVE' : '🔴 DOWN'}
                  </span>
                </div>
                <div className="node-body">
                  <p style={{ color: 'var(--text-secondary)' }}>{node.desc}</p>
                  <button 
                    className="btn btn-secondary" 
                    style={{ width: '100%', padding: '8px 12px', fontSize: '13px', marginTop: '8px' }}
                    onClick={() => {
                      setSelectedNode(node.name);
                      setResult(null);
                    }}
                  >
                    Configure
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

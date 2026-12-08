import React, { useEffect, useState } from 'react';
import { api } from '../services/api';

export default function StatsPage() {
  const [stats, setStats] = useState(null);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState(null);

  const fetchStats = async (showLoading = false) => {
    if (showLoading) setLoading(true);
    try {
      const data = await api.getStats();
      setStats(data);
      setError(null);
    } catch (err) {
      console.error(err);
      setError('Could not connect to storage cluster. Ensure REST API is running.');
    } finally {
      if (showLoading) setLoading(false);
    }
  };

  const handleResetCluster = async () => {
    if (!window.confirm("Are you sure you want to reset the cluster? This will delete all files and reset all statistics.")) {
      return;
    }
    setLoading(true);
    try {
      await api.resetCluster();
      await fetchStats(false);
      alert("Cluster has been successfully reset!");
    } catch (err) {
      console.error(err);
      alert(err.message || "Failed to reset cluster.");
    } finally {
      setLoading(false);
    }
  };

  useEffect(() => {
    fetchStats(true);
    // Poll stats every 3 seconds
    const interval = setInterval(() => fetchStats(false), 3000);
    return () => clearInterval(interval);
  }, []);

  const formatBytes = (bytes) => {
    if (bytes === 0 || bytes === undefined || bytes === null) return '0 B';
    const k = 1024;
    const sizes = ['B', 'KB', 'MB', 'GB'];
    const i = Math.floor(Math.log(bytes) / Math.log(k));
    return parseFloat((bytes / Math.pow(k, i)).toFixed(2)) + ' ' + sizes[i];
  };

  if (loading) {
    return (
      <div style={{ display: 'flex', flexDirection: 'column', alignItems: 'center', justifyContent: 'center', minHeight: '300px', gap: '16px' }}>
        <div className="loader-spinner"></div>
        <p style={{ color: 'var(--text-secondary)' }}>Connecting to cluster metrics...</p>
      </div>
    );
  }

  const hitRate = stats && (stats.cache_hits + stats.cache_misses) > 0
    ? ((stats.cache_hits / (stats.cache_hits + stats.cache_misses)) * 100).toFixed(1)
    : '0.0';

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '32px' }}>
      <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
        <div>
          <h1 className="header-title">Cluster Overview</h1>
          <p className="header-subtitle">Real-time status and telemetry of the distributed blob storage cluster.</p>
        </div>
        <button className="btn btn-danger" onClick={handleResetCluster}>
          Reset Cluster
        </button>
      </div>

      {error && (
        <div className="alert alert-error">
          <span className="alert-icon">⚠️</span>
          <span>{error}</span>
          <button className="btn btn-secondary" style={{ padding: '6px 12px', fontSize: '12px', marginLeft: 'auto' }} onClick={() => fetchStats(true)}>
            Retry Connect
          </button>
        </div>
      )}

      {stats && (
        <>
          {/* Main metrics row */}
          <div className="grid-cols-4">
            <div className="card">
              <div className="card-title">Total Storage Used</div>
              <div className="card-value" style={{ color: 'var(--accent-cyan)' }}>{formatBytes(stats.total_bytes_stored)}</div>
              <div className="card-desc">Across all active replica nodes</div>
            </div>
            <div className="card">
              <div className="card-title">Files Stored</div>
              <div className="card-value" style={{ color: 'var(--accent-blue)' }}>{stats.files_stored}</div>
              <div className="card-desc">Unique user files tracked</div>
            </div>
            <div className="card">
              <div className="card-title">Chunks Stored</div>
              <div className="card-value">{stats.chunks_stored}</div>
              <div className="card-desc">Active chunks replicated</div>
            </div>
            <div className="card">
              <div className="card-title">Cache Hit Rate</div>
              <div className="card-value" style={{ color: 'var(--accent-success)' }}>{hitRate}%</div>
              <div className="card-desc">Cache: {stats.cache_hits} hits / {stats.cache_misses} misses</div>
            </div>
          </div>

          {/* Detailed metrics section */}
          <div className="grid-cols-2">
            <div className="card" style={{ display: 'flex', flexDirection: 'column', gap: '20px' }}>
              <h2 style={{ fontSize: '18px', borderBottom: '1px solid var(--border-color)', paddingBottom: '12px' }}>
                Cluster Operations
              </h2>
              
              <div style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                  <span style={{ color: 'var(--text-secondary)' }}>File Uploads</span>
                  <span style={{ fontFamily: 'var(--mono)', fontWeight: '600' }}>{stats.uploads}</span>
                </div>
                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                  <span style={{ color: 'var(--text-secondary)' }}>File Downloads</span>
                  <span style={{ fontFamily: 'var(--mono)', fontWeight: '600' }}>{stats.downloads}</span>
                </div>
                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                  <span style={{ color: 'var(--text-secondary)' }}>File Deletes</span>
                  <span style={{ fontFamily: 'var(--mono)', fontWeight: '600' }}>{stats.deletes}</span>
                </div>
              </div>
            </div>

            <div className="card" style={{ display: 'flex', flexDirection: 'column', gap: '20px' }}>
              <h2 style={{ fontSize: '18px', borderBottom: '1px solid var(--border-color)', paddingBottom: '12px' }}>
                Cluster Health
              </h2>
              
              <div style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                  <span style={{ color: 'var(--text-secondary)' }}>Node Failures</span>
                  <span style={{ 
                    fontFamily: 'var(--mono)', 
                    fontWeight: '600', 
                    color: stats.node_failures > 0 ? 'var(--accent-danger)' : 'var(--text-primary)' 
                  }}>
                    {stats.node_failures}
                  </span>
                </div>
                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                  <span style={{ color: 'var(--text-secondary)' }}>Node Recoveries</span>
                  <span style={{ fontFamily: 'var(--mono)', fontWeight: '600', color: 'var(--accent-success)' }}>
                    {stats.node_recoveries}
                  </span>
                </div>
                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                  <span style={{ color: 'var(--text-secondary)' }}>Heartbeat Status</span>
                  <span className="badge badge-active">NOMINAL</span>
                </div>
              </div>
            </div>
          </div>
        </>
      )}
    </div>
  );
}

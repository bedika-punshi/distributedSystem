import React, { useState } from 'react';
import { getToken, setToken } from './services/api';
import StatsPage from './pages/StatsPage';
import UploadPage from './pages/UploadPage';
import DownloadPage from './pages/DownloadPage';
import MetadataPage from './pages/MetadataPage';
import RecoveryPage from './pages/RecoveryPage';

export default function App() {
  const [activeTab, setActiveTab] = useState('stats');

  const renderActivePage = () => {
    switch (activeTab) {
      case 'stats':
        return <StatsPage />;
      case 'upload':
        return <UploadPage />;
      case 'download':
        return <DownloadPage />;
      case 'metadata':
        return <MetadataPage />;
      case 'recovery':
        return <RecoveryPage />;
      default:
        return <StatsPage />;
    }
  };

  const navItems = [
    { id: 'stats', label: 'Cluster Stats', icon: '📊' },
    { id: 'upload', label: 'Upload Blob', icon: '📤' },
    { id: 'download', label: 'Retrieve Blob', icon: '📥' },
    { id: 'metadata', label: 'Metadata Registry', icon: '📋' },
    { id: 'recovery', label: 'Node Recovery', icon: '🔧' },
  ];

  return (
    <div className="app-container">
      {/* Sidebar Navigation */}
      <aside className="sidebar">
        <div className="logo-section">
          <div className="logo-icon">D</div>
          <div className="logo-text">DistributedBlob</div>
        </div>

        <nav className="nav-menu">
          {navItems.map((item) => (
            <button
              key={item.id}
              className={`nav-item ${activeTab === item.id ? 'active' : ''}`}
              onClick={() => setActiveTab(item.id)}
            >
              <span className="nav-icon">{item.icon}</span>
              <span>{item.label}</span>
            </button>
          ))}
        </nav>

        <div className="sidebar-footer">
          <input
            type="password"
            className="form-input"
            placeholder="API token (if required)"
            aria-label="API token"
            defaultValue={getToken()}
            onChange={(e) => setToken(e.target.value)}
          />
        </div>
      </aside>

      {/* Main Content Area */}
      <main className="main-content">
        {renderActivePage()}
      </main>
    </div>
  );
}

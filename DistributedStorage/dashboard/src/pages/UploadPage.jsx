import React, { useState, useRef } from 'react';
import { api } from '../services/api';

export default function UploadPage() {
  const [filename, setFilename] = useState('');
  const [content, setContent] = useState('');
  const [uploading, setUploading] = useState(false);
  const [result, setResult] = useState(null); // { success: boolean, message: string }
  const fileInputRef = useRef(null);

  const handleFileChange = (e) => {
    const file = e.target.files[0];
    if (!file) return;

    setFilename(file.name);
    
    const reader = new FileReader();
    reader.onload = (event) => {
      setContent(event.target.result);
    };
    reader.onerror = () => {
      setResult({ success: false, message: 'Failed to read local file contents' });
    };
    reader.readAsText(file);
  };

  const handleUpload = async (e) => {
    e.preventDefault();
    if (!filename.trim()) {
      setResult({ success: false, message: 'Filename is required' });
      return;
    }

    setUploading(true);
    setResult(null);

    try {
      const response = await api.uploadFile(filename, content);
      setResult({ success: true, message: response.message || 'File uploaded successfully' });
      // Reset form
      setFilename('');
      setContent('');
      if (fileInputRef.current) fileInputRef.current.value = '';
    } catch (err) {
      setResult({ success: false, message: err.message || 'An error occurred during upload' });
    } finally {
      setUploading(false);
    }
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: '32px', maxWidth: '800px' }}>
      <div>
        <h1 className="header-title">Upload Blob</h1>
        <p className="header-subtitle">Upload a file into the distributed cluster. The file will be chunked, checksummed, and replicated across nodes.</p>
      </div>

      <div className="card">
        <form onSubmit={handleUpload} style={{ display: 'flex', flexDirection: 'column', gap: '20px' }}>
          
          <div className="form-group">
            <span className="form-label">Step 1: Choose File or Enter Manually</span>
            <div 
              className="upload-dropzone" 
              onClick={() => fileInputRef.current && fileInputRef.current.click()}
            >
              <div className="upload-icon">📤</div>
              <p style={{ fontWeight: '500' }}>Click to select a local file</p>
              <p style={{ fontSize: '12px', color: 'var(--text-muted)' }}>Reads local file contents as text</p>
              <input 
                type="file" 
                ref={fileInputRef} 
                onChange={handleFileChange} 
                style={{ display: 'none' }} 
              />
            </div>
          </div>

          <div className="form-group">
            <label className="form-label" htmlFor="filename">Destination Filename</label>
            <input 
              id="filename"
              type="text" 
              className="form-input" 
              placeholder="e.g. data.txt"
              value={filename} 
              onChange={(e) => setFilename(e.target.value)} 
              required
            />
          </div>

          <div className="form-group">
            <label className="form-label" htmlFor="content">Blob Content (Text)</label>
            <textarea 
              id="content"
              className="form-input" 
              style={{ minHeight: '180px', resize: 'vertical', fontFamily: 'var(--mono)' }} 
              placeholder="Paste file content or type here..."
              value={content} 
              onChange={(e) => setContent(e.target.value)}
            />
          </div>

          {result && (
            <div className={`alert ${result.success ? 'alert-success' : 'alert-error'}`}>
              <span style={{ fontSize: '18px' }}>{result.success ? '✓' : '⚠️'}</span>
              <span>{result.message}</span>
            </div>
          )}

          <div style={{ display: 'flex', justifyContent: 'flex-end' }}>
            <button 
              type="submit" 
              className="btn btn-primary" 
              disabled={uploading || !filename.trim()}
            >
              {uploading ? (
                <>
                  <div className="loader-spinner" style={{ width: '16px', height: '16px', borderWidth: '2px' }}></div>
                  <span>Replicating Chunks...</span>
                </>
              ) : (
                'Upload to Cluster'
              )}
            </button>
          </div>

        </form>
      </div>
    </div>
  );
}

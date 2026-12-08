import { StrictMode, useEffect, useState } from 'react';
import { createRoot } from 'react-dom/client';
import './styles.css';

function App() {
  const [status, setStatus] = useState('Checking database connection…');

  useEffect(() => {
    const request = new AbortController();
    fetch('/api/health/ready', { signal: request.signal })
      .then((response) => {
        setStatus(response.ok ? 'Database connected' : 'Database unavailable');
      })
      .catch(() => {
        if (!request.signal.aborted) setStatus('Backend unavailable');
      });
    return () => request.abort();
  }, []);

  return (
    <main className="mx-auto max-w-2xl px-6 py-16">
      <h1 className="text-3xl font-semibold tracking-tight">Job application tracker</h1>
      <p role="status" className="mt-4 text-slate-600">{status}</p>
    </main>
  );
}

createRoot(document.getElementById('root')!).render(
  <StrictMode><App /></StrictMode>,
);

import { useEffect, useRef, useState } from 'react';
import { createPortal } from 'react-dom';
import {
  LAYOUT_VERSION,
  parseChartDefinitions,
  type DashboardChartDefinition,
} from '@/lib/chart-config';
import { HEADER_ACTION } from '@/lib/styles';

interface ChartLayoutActionsProps {
  charts: DashboardChartDefinition[];
  onImport: (charts: DashboardChartDefinition[]) => void;
}

export function ChartLayoutActions({ charts, onImport }: ChartLayoutActionsProps) {
  const [importing, setImporting] = useState(false);
  const [exportError, setExportError] = useState<string | null>(null);

  function exportLayout() {
    setExportError(null);
    try {
      const data = JSON.stringify({ version: LAYOUT_VERSION, charts }, null, 2);
      const url = URL.createObjectURL(new Blob([`${data}\n`], { type: 'application/json' }));
      const link = document.createElement('a');
      link.href = url;
      link.download = 'libbitcoin-chart-layout.json';
      document.body.append(link);
      try {
        link.click();
      } finally {
        link.remove();
        // Allow the browser to start reading the download before releasing it.
        setTimeout(() => {
          URL.revokeObjectURL(url);
        }, 0);
      }
    } catch {
      setExportError('Could not export the chart layout. Please try again.');
    }
  }

  return (
    <>
      <button type="button" className={HEADER_ACTION} onClick={exportLayout}>
        Export layout
      </button>
      <button
        type="button"
        className={HEADER_ACTION}
        onClick={() => {
          setImporting(true);
        }}
      >
        Import layout
      </button>
      {exportError && (
        <p role="alert" className="text-accentSecondary text-sm">
          {exportError}
        </p>
      )}
      {importing && (
        <ImportLayout
          currentCount={charts.length}
          onCancel={() => {
            setImporting(false);
          }}
          onImport={(next) => {
            onImport(next);
            setImporting(false);
          }}
        />
      )}
    </>
  );
}

function ImportLayout({
  currentCount,
  onCancel,
  onImport,
}: {
  currentCount: number;
  onCancel: () => void;
  onImport: ChartLayoutActionsProps['onImport'];
}) {
  const dialog = useRef<HTMLDialogElement>(null);
  const request = useRef({ version: 0 });
  const [draft, setDraft] = useState<DashboardChartDefinition[] | null>(null);
  const [reading, setReading] = useState(false);
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    const element = dialog.current;
    const pending = request.current;
    element?.showModal();
    return () => {
      pending.version++;
      element?.close();
    };
  }, []);

  async function readLayout(file: File | undefined) {
    const currentRequest = ++request.current.version;
    setDraft(null);
    setError(null);
    setReading(false);
    if (!file) return;
    if (file.size > 1_048_576) {
      setError('Choose a chart layout file smaller than 1 MiB.');
      return;
    }
    setReading(true);
    try {
      const text = await file.text();
      if (currentRequest !== request.current.version) return;
      const parsed = parseChartDefinitions(JSON.parse(text) as unknown);
      if (parsed === null) {
        setError(
          'This file is not a supported chart layout. Export a layout from the dashboard and try again.'
        );
      } else {
        setDraft(parsed);
      }
    } catch {
      if (currentRequest === request.current.version) {
        setError('Could not read this chart layout. Choose a valid JSON layout file.');
      }
    } finally {
      if (currentRequest === request.current.version) setReading(false);
    }
  }

  return createPortal(
    <dialog
      ref={dialog}
      aria-labelledby="import-chart-layout-title"
      onCancel={(event) => {
        event.preventDefault();
        onCancel();
      }}
      className="border-accent/30 bg-surface text-textPrimary fixed inset-0 m-auto max-h-[85vh] w-[calc(100%_-_2rem)] max-w-lg space-y-4 overflow-y-auto rounded-2xl border p-5 shadow-2xl backdrop:bg-black/60"
    >
      <h2 id="import-chart-layout-title" className="text-accent text-xl font-semibold">
        Import chart layout
      </h2>
      <p className="text-textMuted text-sm">
        Import chart settings from an exported layout. Recorded telemetry is not included.
      </p>
      <label className="block space-y-2 text-sm">
        <span>Layout file</span>
        <input
          type="file"
          accept=".json,application/json"
          className="border-accent/30 block w-full min-w-0 rounded-md border p-2"
          onChange={(event) => {
            void readLayout(event.currentTarget.files?.[0]);
          }}
        />
      </label>
      {reading && (
        <p role="status" className="text-textMuted text-sm">
          Reading layout…
        </p>
      )}
      {error && (
        <p role="alert" className="text-accentSecondary text-sm">
          {error}
        </p>
      )}
      {draft !== null && (
        <div role="status" className="space-y-2 text-sm">
          <p>
            This will replace your {String(currentCount)} current charts with {String(draft.length)}{' '}
            imported charts.
          </p>
          {draft.length > 0 && (
            <ol className="text-textMuted max-h-48 list-inside list-decimal overflow-y-auto break-words">
              {draft.map((chart) => (
                <li key={chart.id}>{chart.title}</li>
              ))}
            </ol>
          )}
        </div>
      )}
      <div className="flex flex-wrap justify-end gap-2">
        <button type="button" className={HEADER_ACTION} onClick={onCancel}>
          Cancel
        </button>
        <button
          type="button"
          className={`${HEADER_ACTION} disabled:cursor-not-allowed disabled:opacity-50`}
          disabled={draft === null || reading}
          onClick={() => {
            if (draft !== null) onImport(draft);
          }}
        >
          Replace charts
        </button>
      </div>
    </dialog>,
    document.body
  );
}

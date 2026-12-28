import { useEffect, useId, useRef, useState } from 'react';
import { FunnelIcon } from '@heroicons/react/24/outline';
import { Toggle } from './toggle';

export type FilterMatch = 'any' | 'all';

export interface FilterGroup<Key extends string> {
  label: string;
  classes: ReadonlyArray<{ id: Key; label: string }>;
}

const matches: Array<{ id: FilterMatch; label: string }> = [
  { id: 'any', label: 'Any' },
  { id: 'all', label: 'All' },
];

// A button that opens a panel of classes of txs to show, in groups, each
// turned on and off on its own.
export function TxFilter<Key extends string>({
  groups,
  selected,
  match,
  onChange,
  onMatch,
}: {
  groups: ReadonlyArray<FilterGroup<Key>>;
  selected: ReadonlySet<Key>;
  match: FilterMatch;
  onChange: (selected: ReadonlySet<Key>) => void;
  onMatch: (match: FilterMatch) => void;
}) {
  const [open, setOpen] = useState(false);
  const root = useRef<HTMLDivElement>(null);
  const panelId = useId();

  useEffect(() => {
    if (!open) return;
    const close = (event: PointerEvent) => {
      if (!root.current?.contains(event.target as Node)) setOpen(false);
    };
    const escape = (event: KeyboardEvent) => {
      if (event.key === 'Escape') setOpen(false);
    };
    document.addEventListener('pointerdown', close);
    document.addEventListener('keydown', escape);
    return () => {
      document.removeEventListener('pointerdown', close);
      document.removeEventListener('keydown', escape);
    };
  }, [open]);

  const flip = (id: Key) => {
    const next = new Set(selected);
    if (!next.delete(id)) next.add(id);
    onChange(next);
  };

  return (
    <div ref={root} className="relative">
      <button
        type="button"
        aria-expanded={open}
        aria-controls={panelId}
        onClick={() => {
          setOpen(!open);
        }}
        className={`flex items-center gap-2 rounded-md border px-3 py-2 font-medium ${
          selected.size > 0
            ? 'border-accent/40 bg-accentSecondary/20 text-accent'
            : 'border-accent/30 text-textMuted hover:text-accent hover:bg-accentSecondary/10'
        }`}
      >
        <FunnelIcon aria-hidden="true" className="h-4 w-4" />
        Filter
        {selected.size > 0 && <span className="tabular-nums">· {selected.size}</span>}
      </button>
      {open && (
        <div
          id={panelId}
          role="group"
          aria-label="Filter"
          className="border-accent/40 bg-surface absolute right-0 z-20 mt-2 max-h-[70vh] w-[min(24rem,calc(100vw-3rem))] space-y-3 overflow-y-auto rounded-xl border p-4 shadow-lg"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-textMuted text-xs">Match</span>
            <Toggle label="Match" options={matches} value={match} onChange={onMatch} />
          </div>
          {groups.map((group) => (
            <div key={group.label} className="space-y-1.5">
              <p className="text-accentSecondary text-xs tracking-wide uppercase">{group.label}</p>
              <div className="flex flex-wrap gap-1.5">
                {group.classes.map((option) => (
                  <button
                    key={option.id}
                    type="button"
                    aria-pressed={selected.has(option.id)}
                    onClick={() => {
                      flip(option.id);
                    }}
                    className={`rounded-full border px-2.5 py-1 text-xs font-medium ${
                      selected.has(option.id)
                        ? 'border-accent/40 bg-accentSecondary/20 text-accent'
                        : 'border-accent/30 text-textMuted hover:text-accent hover:bg-accentSecondary/10'
                    }`}
                  >
                    {option.label}
                  </button>
                ))}
              </div>
            </div>
          ))}
          <div className="border-accentSecondary/20 flex justify-end border-t pt-3">
            <button
              type="button"
              disabled={selected.size === 0}
              onClick={() => {
                onChange(new Set());
              }}
              className="text-accent text-xs font-medium hover:underline disabled:pointer-events-none disabled:opacity-50"
            >
              Clear
            </button>
          </div>
        </div>
      )}
    </div>
  );
}

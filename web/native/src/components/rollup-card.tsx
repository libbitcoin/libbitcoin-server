import { type ReactNode, useId, useState } from 'react';
import { ChevronDownIcon } from '@heroicons/react/24/outline';

/** A card of details under a titled bar that rolls it up and down. */
export function RollupCard({ title, children }: { title: string; children: ReactNode }) {
  const [expanded, setExpanded] = useState(true);
  const regionId = useId();
  const headingId = useId();
  return (
    <section className="border-accent/30 bg-surface/80 rounded-xl border" aria-labelledby={headingId}>
      <h2 id={headingId}>
        <button
          type="button"
          aria-expanded={expanded}
          aria-controls={regionId}
          onClick={() => {
            setExpanded((value) => !value);
          }}
          className="text-accent flex w-full items-center justify-between gap-4 rounded-xl px-6 py-4 text-left font-semibold"
        >
          {title}
          <ChevronDownIcon
            aria-hidden="true"
            className={`h-5 w-5 shrink-0 transition-transform ${expanded ? 'rotate-180' : ''}`}
          />
        </button>
      </h2>
      <div id={regionId} hidden={!expanded}>
        {expanded && (
          <div className="border-accent/20 grid gap-4 border-t p-6 text-sm sm:grid-cols-2 lg:grid-cols-3">{children}</div>
        )}
      </div>
    </section>
  );
}

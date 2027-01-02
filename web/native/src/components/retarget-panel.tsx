import { useEffect, useState } from 'react';
import { useRetargetState, useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { formatNumber, formatRelativeTime, formatTimestamp } from '@/lib/utils/format';
import { estimateRetarget, formatChange, formatSpacing, retargetBar } from '@/lib/utils/retarget';

// The estimate moves with time as well as with each block.
const TICK = 60_000;

function useNow() {
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    const timer = setInterval(() => setNow(Date.now()), TICK);
    return () => clearInterval(timer);
  }, []);
  return Math.floor(now / 1000);
}

// Progress of the retarget period at the confirmed top and the estimated
// difficulty change, from the headers of the period. Absent where the network
// does not retarget.
export function RetargetPanel() {
  const forks = useServerConfiguration().data?.forks;
  const { data: state } = useRetargetState(forks?.includes('retarget') ?? false);
  const now = useNow();
  if (!state || !forks) return null;

  const retarget = estimateRetarget(state, now, forks.includes('difficult'));

  const { mined, expected } = retargetBar(retarget);
  const lower = Math.min(mined, expected);
  const ahead = mined >= expected;
  const blocks = retarget.interval - retarget.remaining;
  const progress = `${formatNumber(blocks, { maximumFractionDigits: 0 })} of ${formatNumber(retarget.interval, { maximumFractionDigits: 0 })} blocks, ${formatNumber(retarget.expected, { maximumFractionDigits: 0 })} expected by now (${ahead ? 'ahead' : 'behind'})`;

  return (
    <div className="border-accentSecondary/20 space-y-3 border-t pt-5">
      <div className="flex flex-wrap items-baseline justify-between gap-x-4 gap-y-1">
        <p className="text-accentSecondary text-xs tracking-wide uppercase">
          Difficulty Adjustment{' '}
          <span className="text-accent ml-2 text-base font-semibold tabular-nums normal-case">
            {formatChange(retarget.change)}
          </span>
        </p>
        <p className="text-textMuted text-xs" title={formatTimestamp(retarget.estimate)}>
          {`Block ${formatNumber(retarget.next, { maximumFractionDigits: 0 })} · ${formatRelativeTime(retarget.estimate)}`}
        </p>
      </div>
      <div role="img" aria-label={progress} className="bg-accent/10 relative h-1.5 overflow-hidden rounded-full">
        <div className="bg-accent absolute inset-y-0 left-0" style={{ width: `${lower}%` }} />
        <div
          className={`absolute inset-y-0 ${ahead ? 'bg-accentSecondary' : 'bg-textMuted/40'}`}
          style={{ left: `${lower}%`, width: `${Math.abs(mined - expected)}%` }}
        />
      </div>
      <p className="text-textMuted text-xs">{`${progress}.`}</p>
      <dl className="grid grid-cols-2 gap-3 text-sm sm:grid-cols-4">
        <Stat label="Remaining" value={`${formatNumber(retarget.remaining, { maximumFractionDigits: 0 })} blocks`} />
        <Stat label="Block time" value={formatSpacing(retarget.adjusted)} />
        <Stat label="Previous" value={formatChange(retarget.previous)} />
        <Stat label="Period start" value={formatRelativeTime(retarget.start)} />
      </dl>
    </div>
  );
}

function Stat({ label, value }: { label: string; value: string }) {
  return (
    <div>
      <dt className="text-accentSecondary text-xs tracking-wide uppercase">{label}</dt>
      <dd className="text-textPrimary mt-1 tabular-nums">{value}</dd>
    </div>
  );
}

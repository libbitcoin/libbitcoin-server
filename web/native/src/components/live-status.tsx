import { SpinnerIcon } from '@/components/spinner';
import { useBlockchainEventStatus } from '@/lib/hooks/useBlockchainData';

export type LiveState = 'live' | 'connecting' | 'reconnecting' | 'polling';

const LIVE_TEXT: Record<LiveState, string> = {
  live: 'Live',
  connecting: 'Connecting…',
  reconnecting: 'Reconnecting…',
  polling: 'Polling',
};

/** Whether a page is kept current by notifications. */
export function LiveStatus({ state }: { state: LiveState }) {
  return (
    <p className="text-textMuted flex items-center gap-2 text-sm">
      {state === 'connecting' || state === 'reconnecting' ? (
        <SpinnerIcon className="h-3 w-3" />
      ) : (
        <span
          aria-hidden="true"
          className={`inline-block h-2 w-2 rounded-full ${state === 'live' ? 'bg-emerald-400' : 'bg-amber-400'}`}
        />
      )}
      {LIVE_TEXT[state]}
    </p>
  );
}

/** Whether the socket of the client is carrying notifications. */
export function SocketStatus() {
  const { transport } = useBlockchainEventStatus();
  return (
    <LiveStatus state={transport === 'websocket' ? 'live' : transport === 'polling' ? 'polling' : 'connecting'} />
  );
}

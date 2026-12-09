import { useEffect, useRef, useState } from 'react';
import { useBlockchainClient } from '@/lib/api/client';
import { openOutputFeed, outputNotice, type OutputPhase, type OutputState } from '@/lib/output-feed';
import { notifyBrowser } from '@/lib/utils/notify';

/** An output and its spenders kept current, each change announced. */
export function useOutputFeed(txid: string, index: number | undefined) {
  const client = useBlockchainClient();
  const [phase, setPhase] = useState<OutputPhase>('connecting');
  const [output, setOutput] = useState<OutputState>();
  const [removed, setRemoved] = useState<string>();
  const last = useRef<OutputState>(undefined);

  useEffect(() => {
    last.current = undefined;
    setOutput(undefined);
    setRemoved(undefined);
    if (!txid || index === undefined) return;

    return openOutputFeed(
      client,
      txid,
      index,
      (frame) => {
        if (frame.kind === 'none') return;
        const next = frame.kind === 'output' ? frame.output : undefined;
        const notice = outputNotice(last.current, next, frame.kind === 'removed' ? frame.reason : undefined);
        last.current = next;
        setOutput(next);
        setRemoved(frame.kind === 'removed' ? frame.reason : undefined);
        if (notice) notifyBrowser(notice.title, notice.body, () => undefined);
      },
      setPhase
    );
  }, [client, txid, index]);

  return { live: phase === 'connected' && output !== undefined, phase, output, removed };
}

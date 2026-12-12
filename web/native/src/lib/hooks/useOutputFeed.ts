import { useEffect, useState } from 'react';
import { useBlockchainClient } from '@/lib/api/client';
import { openOutputFeed, outputNotice, type OutputPhase, type OutputState } from '@/lib/output-feed';
import { notifyBrowser } from '@/lib/utils/notify';

/** An output and its spenders kept current, each change announced. */
export function useOutputFeed(txid: string, index: number | undefined) {
  const client = useBlockchainClient();
  const [phase, setPhase] = useState<OutputPhase>('connecting');
  const [output, setOutput] = useState<OutputState>();
  const [removed, setRemoved] = useState<string>();

  useEffect(() => {
    setOutput(undefined);
    setRemoved(undefined);
    if (!txid || index === undefined) return;

    // Keep the comparison across resubscriptions, but never across outputs.
    let previous: OutputState | undefined;
    const subscribe = () => openOutputFeed(
      client,
      txid,
      index,
      (frame) => {
        if (frame.kind === 'none') return;
        const next = frame.kind === 'output' ? frame.output : undefined;
        const notice = outputNotice(previous, next, frame.kind === 'removed' ? frame.reason : undefined);
        previous = next;
        setOutput(next);
        setRemoved(frame.kind === 'removed' ? frame.reason : undefined);
        if (notice) notifyBrowser(notice.title, notice.body, () => undefined);
      },
      setPhase
    );
    let close = subscribe();
    // A cached output height overrides the transaction's block on output pages.
    // Ask for a fresh snapshot when the confirmed branch changes.
    const unsubscribe = client.subscribeToEvents((event) => {
      if (event.type !== 'block.new' || event.contiguous) return;
      close();
      setOutput(undefined);
      setRemoved(undefined);
      close = subscribe();
    });
    return () => {
      unsubscribe();
      close();
    };
  }, [client, txid, index]);

  return { live: phase === 'connected' && output !== undefined, phase, output, removed };
}

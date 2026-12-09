import { z } from 'zod';
import type { BlockchainClient } from '@/lib/api/client';
import { formatHash } from '@/lib/utils/format';

const pointSchema = z.object({
  hash: z.string(),
  index: z.number(),
  height: z.number().nullable(),
});

const outputSchema = pointSchema.extend({
  spenders: z.array(pointSchema),
});

const removedSchema = z.object({
  hash: z.string(),
  index: z.number(),
  removed: z.string(),
});

export type OutputPoint = z.infer<typeof pointSchema>;
export type OutputState = z.infer<typeof outputSchema>;

/** An output and its spenders, or its removal with the reason, or neither. */
export type OutputFrame =
  | { kind: 'output'; output: OutputState }
  | { kind: 'removed'; reason: string }
  | { kind: 'none' };

export type OutputPhase = 'connecting' | 'connected' | 'reconnecting';

/** The native target that subscribes to an output. */
export function outputTarget(txid: string, index: number): string {
  return `/v1/output/${txid}/${String(index)}/subscribe?format=json`;
}

/** The native target that ends the subscription of an output. */
export function outputStopTarget(txid: string, index: number): string {
  return `/v1/output/${txid}/${String(index)}/subscribe?stop=true`;
}

// A response or notification of the output, other frames as none.
export function parseOutputFrame(text: string, txid: string, index: number): OutputFrame {
  try {
    if (text.trim() === '') return { kind: 'none' };
    const value: unknown = JSON.parse(text);
    const notice = typeof value === 'object' && value !== null && 'notify' in value;
    if (notice && (value as { notify?: unknown }).notify !== 'output') return { kind: 'none' };
    const data = notice ? (value as { data?: unknown }).data : value;

    const output = outputSchema.safeParse(data);
    if (output.success && output.data.hash === txid && output.data.index === index)
      return { kind: 'output', output: output.data };

    const removed = removedSchema.safeParse(data);
    if (removed.success && removed.data.hash === txid && removed.data.index === index)
      return { kind: 'removed', reason: removed.data.removed };
  } catch {
    // Error responses are text.
  }
  return { kind: 'none' };
}

// The output on a channel of the client's socket, subscribed on each
// connection and stopped when closed, each frame to the listener.
export function openOutputFeed(
  client: Pick<BlockchainClient, 'openChannel'>,
  txid: string,
  index: number,
  listener: (frame: OutputFrame) => void,
  status: (phase: OutputPhase) => void
): () => void {
  let send: ((target: string, reply: (text: string) => void) => void) | undefined;
  let stopped = false;
  const receive = (text: string) => {
    if (!stopped) listener(parseOutputFrame(text, txid, index));
  };

  status('connecting');
  const leave = client.openChannel?.({
    open: (sender) => {
      send = sender;
      status('connected');
      send(outputTarget(txid, index), receive);
    },
    notify: receive,
    close: () => {
      send = undefined;
      if (!stopped) status('reconnecting');
    },
  });

  return () => {
    send?.(outputStopTarget(txid, index), () => undefined);
    stopped = true;
    leave?.();
  };
}

const spent = (point: OutputPoint) => `${formatHash(point.hash, 8)}:${String(point.index)}`;
const confirmed = (points: readonly OutputPoint[]) => points.find((point) => point.height !== null);
const pooled = (points: readonly OutputPoint[]) => points.filter((point) => point.height === null);

// The browser notice of a change of the output or of its tx, if any.
export function outputNotice(
  previous: OutputState | undefined,
  next: OutputState | undefined,
  reason?: string
): { title: string; body: string } | undefined {
  if (!previous) return undefined;
  const tx = formatHash(previous.hash, 8);
  if (!next)
    return { title: 'Transaction dropped', body: `${tx} is ${reason ?? 'no longer confirmable'}.` };

  if (previous.height === null && next.height !== null)
    return { title: 'Transaction confirmed', body: `${tx} at height ${String(next.height)}.` };
  if (previous.height !== null && next.height === null)
    return { title: 'Transaction unconfirmed', body: `${tx} returned to the pool by a reorganization.` };

  const was = confirmed(previous.spenders);
  const now = confirmed(next.spenders);
  const output = `${tx}:${String(next.index)}`;
  if (now && (!was || was.hash !== now.hash))
    return { title: 'Output spent', body: `${output} by ${spent(now)} at height ${String(now.height)}.` };
  if (was && !now)
    return { title: 'Output unspent', body: `${output} spend returned to the pool by a reorganization.` };

  const before = pooled(previous.spenders).map(spent).sort().join();
  const after = pooled(next.spenders);
  if (after.map(spent).sort().join() === before) return undefined;
  if (after.length === 0) return { title: 'Output unspent', body: `${output} pending spend left the pool.` };
  if (after.length === 1) return { title: 'Output spending', body: `${output} by ${spent(after[0])}, pending.` };
  return { title: 'Output conflict', body: `${output} by ${String(after.length)} pending transactions.` };
}

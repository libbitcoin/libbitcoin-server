import { z } from 'zod';
import { errorStatus } from './errors';
import { fetchJson } from './providers/libbitcoin';

const hash = z
  .string()
  .regex(/^[0-9a-f]{64}$/iu)
  .transform((value) => value.toLowerCase());
const index = z.number().int().min(0).max(0xffffffff);
const amount = z.number().int().nonnegative().max(Number.MAX_SAFE_INTEGER);
const point = z.object({ hash, index });
const spenders = z.array(point);
const inputs = z.array(z.object({ point }));
const outputs = z.array(z.object({ value: amount }));
const details = z.object({
  coinbase: z.boolean(),
  confirmable: z.boolean().optional(),
  confirmed: z.object({ height: index }).optional(),
  fee: amount.optional(),
  virtual: amount.optional(),
});

export type GraphPoint = z.infer<typeof point>;
export interface GraphTransaction {
  txid: string;
  status: 'confirmed' | 'unconfirmed' | 'unconfirmable';
  coinbase: boolean;
  height?: number;
  fee?: number;
  virtual?: number;
  // Null means unavailable, never an empty transaction or an unspent output.
  inputs: GraphPoint[] | null;
  outputs: number[] | null;
}

async function readDetails(endpoint: string, txid: string, signal: AbortSignal) {
  const detail = details.parse(await fetchJson(endpoint, `/v1/tx/${txid}/details`, undefined, signal));
  return {
    txid,
    status: detail.confirmed
      ? 'confirmed'
      : detail.confirmable || detail.coinbase
        ? 'unconfirmed'
        : 'unconfirmable',
    coinbase: detail.coinbase,
    height: detail.confirmed?.height,
    fee: detail.coinbase ? undefined : detail.fee,
    virtual: detail.virtual,
  } as const;
}

async function readInputs(endpoint: string, txid: string, signal: AbortSignal) {
  const raw = await fetchJson(endpoint, `/v1/input/${txid}?format=json&witness=false`, undefined, signal);
  return inputs.parse(raw).map((input) => input.point);
}

async function readOutputs(endpoint: string, txid: string, signal: AbortSignal) {
  const raw = await fetchJson(endpoint, `/v1/output/${txid}`, undefined, signal);
  return outputs.parse(raw).map((output) => output.value);
}

/** Stop at a confirmed parent. Ancestor analysis never needs outputs or witnesses. */
export async function fetchGraphAncestor(
  endpoint: string,
  txid: string,
  signal: AbortSignal
): Promise<GraphTransaction> {
  hash.parse(txid);
  const detail = await readDetails(endpoint, txid, signal);
  const points = detail.status === 'confirmed' ? null : await readInputs(endpoint, txid, signal);
  return { ...detail, inputs: points?.length ? points : null, outputs: null };
}

/** Read only graph data; do not resolve every input's previous output or fetch witnesses. */
export async function fetchGraphTransaction(
  endpoint: string,
  txid: string,
  signal: AbortSignal,
  cached?: GraphTransaction
): Promise<GraphTransaction> {
  hash.parse(txid);
  const [detailResult, inputResult, outputResult] = await Promise.allSettled([
    readDetails(endpoint, txid, signal),
    cached?.inputs ?? readInputs(endpoint, txid, signal),
    cached?.outputs ?? readOutputs(endpoint, txid, signal),
  ]);
  signal.throwIfAborted();
  if (detailResult.status === 'rejected') throw detailResult.reason;
  return {
    ...detailResult.value,
    inputs: inputResult.status === 'fulfilled' ? inputResult.value : null,
    outputs: outputResult.status === 'fulfilled' ? outputResult.value : null,
  };
}

/** All known spending inputs, including unconfirmed and conflicting transactions. */
export async function fetchGraphSpenders(
  endpoint: string,
  txid: string,
  output: number,
  signal: AbortSignal
): Promise<GraphPoint[]> {
  hash.parse(txid);
  index.parse(output);
  try {
    const path = `/v1/output/${txid}/${String(output)}/spenders`;
    return spenders.parse(await fetchJson(endpoint, path, undefined, signal));
  } catch (error) {
    // This native endpoint returns 404 when there are no known spenders.
    if (errorStatus(error) === 404) return [];
    throw error;
  }
}

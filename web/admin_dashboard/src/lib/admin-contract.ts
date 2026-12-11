import { z } from 'zod';

interface LogLevel {
  id: number;
  name: string;
  label: string;
  disabled?: boolean;
}

// Disabled levels are shown but never requested from the server.
export const LOG_LEVELS: readonly LogLevel[] = [
  { id: 0, name: 'application', label: 'Application' },
  { id: 1, name: 'news', label: 'News' },
  { id: 2, name: 'session', label: 'Session' },
  { id: 3, name: 'protocol', label: 'Protocol' },
  { id: 4, name: 'proxy', label: 'Proxy', disabled: true },
  { id: 5, name: 'remote', label: 'Remote' },
  { id: 6, name: 'fault', label: 'Fault' },
  { id: 7, name: 'quitting', label: 'Quitting' },
  { id: 9, name: 'verbose', label: 'Verbose', disabled: true },
];

export type EventCategory =
  | 'headers'
  | 'blocks'
  | 'transactions'
  | 'chain'
  | 'mining'
  | 'timing'
  | 'pool'
  | 'peers';
export type EventValueKind =
  | 'height'
  | 'count'
  | 'fee-rate'
  | 'seconds'
  | 'milliseconds'
  | 'microseconds'
  | 'direction'
  | 'reason'
  | 'link'
  | 'unknown';

interface EventDefinition {
  id: number;
  name: string;
  label: string;
  category: EventCategory;
  valueKind: EventValueKind;
}

export const EVENT_DEFINITIONS = [
  {
    id: 0,
    name: 'header_archived',
    label: 'Header archived',
    category: 'headers',
    valueKind: 'height',
  },
  {
    id: 1,
    name: 'header_organized',
    label: 'Header organized',
    category: 'headers',
    valueKind: 'height',
  },
  {
    id: 2,
    name: 'header_reorganized',
    label: 'Header reorganized',
    category: 'headers',
    valueKind: 'height',
  },
  {
    id: 3,
    name: 'block_archived',
    label: 'Block archived',
    category: 'blocks',
    valueKind: 'height',
  },
  {
    id: 4,
    name: 'block_validated',
    label: 'Block validated',
    category: 'blocks',
    valueKind: 'height',
  },
  {
    id: 5,
    name: 'block_confirmed',
    label: 'Block confirmed',
    category: 'blocks',
    valueKind: 'height',
  },
  {
    id: 6,
    name: 'block_unconfirmable',
    label: 'Block unconfirmable',
    category: 'blocks',
    valueKind: 'height',
  },
  {
    id: 7,
    name: 'block_organized',
    label: 'Block organized',
    category: 'chain',
    valueKind: 'height',
  },
  {
    id: 8,
    name: 'block_reorganized',
    label: 'Block reorganized',
    category: 'chain',
    valueKind: 'height',
  },
  {
    id: 9,
    name: 'tx_archived',
    label: 'Transaction archived',
    category: 'transactions',
    valueKind: 'fee-rate',
  },
  {
    id: 10,
    name: 'tx_refused',
    label: 'Tx refused',
    category: 'peers',
    valueKind: 'count',
  },
  {
    id: 11,
    name: 'tx_unserved',
    label: 'Tx not received',
    category: 'peers',
    valueKind: 'count',
  },
  {
    id: 12,
    name: 'tx_dropped',
    label: 'Peer dropped for tx',
    category: 'peers',
    valueKind: 'count',
  },
  {
    id: 13,
    name: 'channel_opened',
    label: 'Peer opened',
    category: 'peers',
    valueKind: 'direction',
  },
  {
    id: 14,
    name: 'channel_closed',
    label: 'Peer closed',
    category: 'peers',
    valueKind: 'reason',
  },
  {
    id: 15,
    name: 'template_issued',
    label: 'Block template issued',
    category: 'mining',
    valueKind: 'count',
  },
  {
    id: 16,
    name: 'rig_registered',
    label: 'Rig registered',
    category: 'mining',
    valueKind: 'link',
  },
  {
    id: 17,
    name: 'rig_deregistered',
    label: 'Rig deregistered',
    category: 'mining',
    valueKind: 'link',
  },
  {
    id: 18,
    name: 'share_accepted',
    label: 'Share accepted',
    category: 'mining',
    valueKind: 'link',
  },
  {
    id: 19,
    name: 'share_rejected',
    label: 'Share rejected',
    category: 'mining',
    valueKind: 'link',
  },
  {
    id: 20,
    name: 'block_found',
    label: 'Block found',
    category: 'mining',
    valueKind: 'link',
  },
  {
    id: 21,
    name: 'pool_rows',
    label: 'Pool rows',
    category: 'pool',
    valueKind: 'count',
  },
  {
    id: 22,
    name: 'snapshot_secs',
    label: 'Snapshot',
    category: 'timing',
    valueKind: 'seconds',
  },
  {
    id: 23,
    name: 'trim_msecs',
    label: 'Trim',
    category: 'timing',
    valueKind: 'milliseconds',
  },
  {
    id: 24,
    name: 'reload_msecs',
    label: 'Store reload',
    category: 'timing',
    valueKind: 'milliseconds',
  },
  {
    id: 25,
    name: 'block_usecs',
    label: 'Serve block',
    category: 'timing',
    valueKind: 'microseconds',
  },
  {
    id: 26,
    name: 'ancestry_msecs',
    label: 'Serve ancestry',
    category: 'timing',
    valueKind: 'milliseconds',
  },
  {
    id: 27,
    name: 'filter_msecs',
    label: 'Serve filter',
    category: 'timing',
    valueKind: 'milliseconds',
  },
  {
    id: 28,
    name: 'filterhashes_msecs',
    label: 'Serve filter hashes',
    category: 'timing',
    valueKind: 'milliseconds',
  },
  {
    id: 29,
    name: 'filterchecks_msecs',
    label: 'Serve filter checkpoints',
    category: 'timing',
    valueKind: 'milliseconds',
  },
  {
    id: 30,
    name: 'ecdsa_secs',
    label: 'ECDSA batch verification',
    category: 'timing',
    valueKind: 'seconds',
  },
  {
    id: 31,
    name: 'schnorr_secs',
    label: 'Schnorr batch verification',
    category: 'timing',
    valueKind: 'seconds',
  },
  {
    id: 32,
    name: 'silent_secs',
    label: 'Silent payment scan',
    category: 'timing',
    valueKind: 'seconds',
  },
  {
    id: 33,
    name: 'validate_usecs',
    label: 'Block validation',
    category: 'timing',
    valueKind: 'microseconds',
  },
  {
    id: 34,
    name: 'top_usecs',
    label: 'Header to top',
    category: 'timing',
    valueKind: 'microseconds',
  },
  {
    id: 35,
    name: 'pool_submit_usecs',
    label: 'Pool submit',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 36,
    name: 'pool_coverage_usecs',
    label: 'Pool coverage',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 37,
    name: 'pool_connect_usecs',
    label: 'Pool script connect',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 38,
    name: 'pool_admit_usecs',
    label: 'Pool admission',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 39,
    name: 'pool_compact_usecs',
    label: 'Pool compact block fill',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 40,
    name: 'pool_block_in_usecs',
    label: 'Pool organized block',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 41,
    name: 'pool_block_out_usecs',
    label: 'Pool reorganized block',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 42,
    name: 'pool_context_usecs',
    label: 'Pool context sweep',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 43,
    name: 'pool_template_usecs',
    label: 'Pool template',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 44,
    name: 'pool_project_usecs',
    label: 'Pool fee projection',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 45,
    name: 'pool_confirmable_usecs',
    label: 'Pool confirmable scan',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 46,
    name: 'pool_compaction_usecs',
    label: 'Pool compaction',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 47,
    name: 'pool_arrivals_usecs',
    label: 'Pool arrivals seed',
    category: 'pool',
    valueKind: 'microseconds',
  },
  {
    id: 48,
    name: 'rig_compaction_usecs',
    label: 'Rig compaction',
    category: 'mining',
    valueKind: 'microseconds',
  },
  { id: 49, name: 'unknown', label: 'Unknown', category: 'chain', valueKind: 'unknown' },
] as const satisfies readonly EventDefinition[];

// JavaScript Date supports at most 100,000,000 days from the Unix epoch.
const adminTimestampSchema = z.number().int().nonnegative().max(8_640_000_000_000_000);

const adminLogFrameSchema = z.object({
  level: z.number().int().nonnegative(),
  time: adminTimestampSchema,
  message: z.string(),
});

const adminEventFrameSchema = z.object({
  event: z.number().int().nonnegative(),
  value: z.number().nonnegative(),
  time: adminTimestampSchema,
});

const adminAckFrameSchema = z.object({
  previous: z.number().nonnegative(),
});

const miningCountSchema = z.number().int().nonnegative();

const miningShareSchema = z.object({
  time: adminTimestampSchema,
  height: miningCountSchema,
  difficulty: z.number().nonnegative(),
  result: z.string(),
});

// The row of a rig and the names of its workers.
const miningIdentitySchema = z.object({
  id: z.string(),
  service: z.string(),
  transport: z.string(),
  address: z.string(),
  client: z.string(),
  workers: z.array(z.string()),
  connected: adminTimestampSchema,
  rejected: miningCountSchema,
});

const miningRigSchema = miningIdentitySchema.extend({
  difficulty: z.number().nonnegative(),
  hashrate: z.number().nonnegative(),
  accepted: miningCountSchema,
  blocks: miningCountSchema,
  last_share: adminTimestampSchema.nullable(),
  shares: z.array(miningShareSchema),
  history: z.array(z.tuple([adminTimestampSchema, z.number().nonnegative()])),
});

const miningBlockSchema = z.object({
  hash: z.string(),
  height: miningCountSchema,
  time: adminTimestampSchema,
  rig: z.string(),
});

// The rigs of the mining pool and the blocks they found.
const adminMiningFrameSchema = z.object({
  rigs: z.array(miningRigSchema),
  blocks: z.array(miningBlockSchema),
});

// A share (or block) row, with the rig and name of its worker.
const miningCreditSchema = miningShareSchema.extend({
  share: miningCountSchema,
  rig: z.string(),
  worker: z.string(),
  hash: z.string().optional(),
});

// The row of a mining pool event, each sent as the event occurs.
const adminMiningEventFrameSchema = z.union([
  z.object({ registered: miningIdentitySchema }),
  z.object({ deregistered: z.object({ rig: z.string(), reason: z.string() }) }),
  z.object({ accepted: miningCreditSchema }),
  z.object({ rejected: z.object({ rig: z.string(), count: miningCountSchema }) }),
  z.object({ found: miningCreditSchema }),
]);

const MINING_EVENT_KEYS = [
  'registered',
  'deregistered',
  'accepted',
  'rejected',
  'found',
] as const;

export const adminFrameSchema = z.union([
  adminLogFrameSchema,
  adminEventFrameSchema,
  adminAckFrameSchema,
  adminMiningFrameSchema,
  adminMiningEventFrameSchema,
]);

export type AdminLogFrame = z.infer<typeof adminLogFrameSchema>;
export type AdminEventFrame = z.infer<typeof adminEventFrameSchema>;
export type AdminAckFrame = z.infer<typeof adminAckFrameSchema>;
export type AdminMiningFrame = z.infer<typeof adminMiningFrameSchema>;
export type AdminMiningEventFrame = z.infer<typeof adminMiningEventFrameSchema>;
export type MiningIdentity = z.infer<typeof miningIdentitySchema>;
export type MiningCredit = z.infer<typeof miningCreditSchema>;
export type MiningRig = z.infer<typeof miningRigSchema>;
export type AdminFrame = z.infer<typeof adminFrameSchema>;

export const ALL_LOG_FILTER = LOG_LEVELS.reduce(
  (filter, level) => (level.disabled ? filter : filter | (1 << level.id)),
  0
);
export const FAULT_LOG_FILTER = 2 ** 6;
export const DEFAULT_LOG_FILTER = FAULT_LOG_FILTER;
export const OPERATIONAL_LOG_FILTER = 2 ** 0 + 2 ** 1 + 2 ** 2 + 2 ** 6 + 2 ** 7;
/** Events whose information the page reads from polled metrics instead. */
export const POLLED_EVENT_IDS: readonly number[] = EVENT_DEFINITIONS.filter((definition) =>
  ['channel_opened', 'channel_closed'].includes(definition.name)
).map((definition) => definition.id);

/** Events that do not occur while the service is up. */
export const UNSERVED_EVENT_IDS: readonly number[] = EVENT_DEFINITIONS.filter(
  (definition) => definition.name === 'reload_msecs'
).map((definition) => definition.id);

export const STREAMED_EVENT_FILTER = EVENT_DEFINITIONS.reduce(
  (filter, definition) => (POLLED_EVENT_IDS.includes(definition.id) ? filter : filter + 2 ** definition.id),
  0
);

export function includesLogLevel(filter: number, level: number): boolean {
  return (
    Number.isInteger(level) &&
    level >= 0 &&
    level < 31 &&
    (filter & ALL_LOG_FILTER & (1 << level)) !== 0
  );
}

export function isAdminLogFrame(frame: AdminFrame): frame is AdminLogFrame {
  return 'level' in frame;
}

export function isAdminEventFrame(frame: AdminFrame): frame is AdminEventFrame {
  return 'event' in frame;
}

export function isAdminAckFrame(frame: AdminFrame): frame is AdminAckFrame {
  return 'previous' in frame;
}

export function isAdminMiningFrame(frame: AdminFrame): frame is AdminMiningFrame {
  return 'rigs' in frame;
}

export function isAdminMiningEventFrame(frame: AdminFrame): frame is AdminMiningEventFrame {
  return MINING_EVENT_KEYS.some((key) => key in frame);
}

// The first header archived, which begins a synchronization from genesis.
export function isFirstHeaderFrame(frame: AdminFrame): boolean {
  return isAdminEventFrame(frame) && frame.event === 0 && frame.value === 1;
}

// The data of a notification (enveloped by its type), else the response.
export function unwrapNotification(value: unknown): unknown {
  return value && typeof value === 'object' && !Array.isArray(value) && 'notify' in value && 'data' in value
    ? value.data
    : value;
}

export function parseAdminFrame(text: string): AdminFrame | null {
  try {
    const parsed: unknown = JSON.parse(text) as unknown;
    const value = unwrapNotification(parsed);
    if (!value || typeof value !== 'object' || Array.isArray(value)) return null;
    // Select a schema directly instead of testing every union branch per event.
    const schema =
      'level' in value
        ? adminLogFrameSchema
        : 'event' in value
          ? adminEventFrameSchema
          : 'rigs' in value
            ? adminMiningFrameSchema
            : MINING_EVENT_KEYS.some((key) => key in value)
              ? adminMiningEventFrameSchema
              : adminAckFrameSchema;
    const result = schema.safeParse(value);
    return result.success ? result.data : null;
  } catch {
    return null;
  }
}

export function getEventDefinition(event: number): EventDefinition {
  return (
    EVENT_DEFINITIONS[event] ?? {
      id: event,
      name: `event_${String(event)}`,
      label: `Event ${String(event)}`,
      category: 'chain',
      valueKind: 'unknown',
    }
  );
}

export function getLogLevel(level: number) {
  return (
    LOG_LEVELS.find((item) => item.id === level) ?? {
      id: level,
      name: `level_${String(level)}`,
      label: `Level ${String(level)}`,
    }
  );
}

export function eventValueInMilliseconds(event: number, value: number): number | null {
  switch (getEventDefinition(event).valueKind) {
    case 'seconds': {
      return value * 1_000;
    }
    case 'milliseconds': {
      return value;
    }
    case 'microseconds': {
      return value / 1_000;
    }
    default: {
      return null;
    }
  }
}

import { z } from 'zod';

const sampleSchema = z.object({
  name: z.string(),
  labels: z.record(z.string(), z.string()),
  value: z.number(),
});

const familySchema = z.object({
  name: z.string(),
  type: z.string(),
  samples: z.array(sampleSchema),
});
const familiesSchema = z.array(familySchema);

export type MetricSample = z.infer<typeof sampleSchema>;
export type MetricFamily = z.infer<typeof familySchema>;

/** The families of the node's json metrics that have samples, in order. */
export function parseMetrics(text: string): MetricFamily[] {
  return toFamilies(JSON.parse(text));
}

/** The families of parsed json metrics that have samples, in order. */
export function toFamilies(value: unknown): MetricFamily[] {
  return familiesSchema.parse(value).filter((family) => family.samples.length > 0);
}

/** The identity of a sample within its family: its name and labels. */
export function sampleKey(sample: MetricSample): string {
  const labels = Object.entries(sample.labels)
    .map(([key, value]) => `${key}="${value}"`)
    .join(',');
  return `${sample.name}{${labels}}`;
}

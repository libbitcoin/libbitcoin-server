import type { ReactNode } from 'react';

const paths = {
  block: 'M12 2 22 7.3V17L12 22 2 17V7.3Z M2 7.3l10 5.2 10-5.2 M12 12.5V22 M7 4.7l10 5.2',
  activity: 'M1.8 12h5l3.3-9.2 4.3 18.4 3.1-9.2h4.7',
  pool: 'M12 2 22 7 12 12 2 7Z M2 12l10 5 10-5 M2 17l10 5 10-5',
  fee: 'M4 19v-5m5 5V9m5 10V5m5 14V2',
  server:
    'M4.5 3h15a2 2 0 0 1 2 2v3a2 2 0 0 1-2 2h-15a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2Z ' +
    'M4.5 14h15a2 2 0 0 1 2 2v3a2 2 0 0 1-2 2h-15a2 2 0 0 1-2-2v-3a2 2 0 0 1 2-2Z ' +
    'M6 6.5h.1m3 0h.1 M6 17.5h.1m3 0h.1',
  clock: 'M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0ZM12 6.5V12l3.7 2.4',
  timer: 'M20 14a8 8 0 1 1-16 0 8 8 0 1 1 16 0ZM9 2h6m-3 0v4m0 8 3-3m3-3 2-2',
  signal: 'M4 19v-2M9 19v-7m5 7V8m5 11V4',
  chevron: 'm6 9 6 6 6-6',
  link: 'M6 18 18 6 M7 6h11v11',
};

export function MetricIcon({ name, className }: { name: keyof typeof paths; className?: string }) {
  return (
    <svg
      aria-hidden="true"
      className={`inline-block size-4 shrink-0 ${className ?? ''}`}
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth="1.75"
      strokeLinecap="round"
      strokeLinejoin="round"
    >
      <path d={paths[name]} />
    </svg>
  );
}

interface MetricItemProps {
  icon: ReactNode;
  label: string;
  value: ReactNode;
  detail: ReactNode;
}

export function MetricItem({ icon, label, value, detail }: MetricItemProps) {
  return (
    <div className="border-accentSecondary/20 min-w-0 odd:pr-3 even:border-l even:pl-3 sm:odd:pr-5 sm:even:pl-5 lg:not-first:border-l lg:not-first:pl-5 lg:not-last:pr-5 xl:not-first:pl-7 xl:not-last:pr-7">
      <dt className="flex items-center gap-1.5 text-sm font-medium max-[365px]:text-[13px] sm:gap-2 sm:text-[15px] max-[365px]:[&>svg]:hidden sm:[&>svg]:size-4.5">
        {icon}
        {label}
      </dt>
      <dd className="mt-1.5 mb-1 text-[clamp(1.5rem,7vw,1.7rem)] leading-tight font-semibold tracking-tight wrap-anywhere sm:mt-2 sm:text-[2.125rem]">
        {value}
      </dd>
      <dd className="text-textMuted text-[13px] leading-5 wrap-anywhere xl:text-sm">{detail}</dd>
    </div>
  );
}

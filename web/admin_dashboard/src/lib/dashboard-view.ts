// The views of the dashboard, the overview being the default.
const VIEWS = ['overview', 'logs', 'events', 'mining', 'wallet', 'metrics'] as const;

export type DashboardView = (typeof VIEWS)[number];

// The view of a path (/v1/<view>), else overview.
export function viewOf(path: string): DashboardView {
  const view = /^\/v1\/([a-z]+)\/?$/u.exec(path)?.[1];
  return VIEWS.find((item) => item !== 'overview' && item === view) ?? 'overview';
}

// The path of a view, the root for the overview.
export function pathOf(view: DashboardView): string {
  return view === 'overview' ? '/' : `/v1/${view}`;
}

// The views of the dashboard, the overview being the default.
const VIEWS = ['overview', 'logs', 'events', 'mining'] as const;

export type DashboardView = (typeof VIEWS)[number];

// The view named by the view parameter of the query string, else overview.
export function viewOf(search: string): DashboardView {
  const view = new URLSearchParams(search).get('view');
  return VIEWS.find((item) => item === view) ?? 'overview';
}

// The query string of a view, empty for the overview.
export function searchOf(view: DashboardView): string {
  return view === 'overview' ? '' : `?view=${view}`;
}

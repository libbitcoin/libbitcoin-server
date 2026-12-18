import { getEventDefinition, type EventCategory } from './admin-contract';
import type { RecentEvent } from './live-metrics';
import { streamWindow } from './stream-window';

export interface EventQuery {
  search: string;
  category: EventCategory | 'all';
  offset: number;
}

export interface EventWindow {
  events: readonly RecentEvent[];
  retained: number;
  matched: number;
  offset: number;
}

export function selectEventWindow(events: readonly RecentEvent[], query: EventQuery): EventWindow {
  const search = query.search.trim().toLowerCase();
  const accepts = (event: RecentEvent) => {
    const definition = getEventDefinition(event.event);
    return (
      (query.category === 'all' || definition.category === query.category) &&
      (!search ||
        definition.name.includes(search) ||
        definition.label.toLowerCase().includes(search) ||
        String(event.value).includes(search))
    );
  };
  const filtered = query.category !== 'all' || search !== '';
  const { rows, ...window } = streamWindow(events, query.offset, filtered ? accepts : undefined);
  return { events: rows, ...window };
}

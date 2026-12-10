import { useEffect, useLayoutEffect, useRef } from 'react';
import { NavigationType, Outlet, useLocation, useNavigationType } from 'react-router-dom';

const SCROLL_STORAGE_KEY = 'blockchainExplorerScrollPositions';
const RESTORE_LIMIT_MS = 10_000;
const INPUTS = ['wheel', 'touchstart', 'keydown', 'mousedown'] as const;

function loadPositions(): Map<string, number> {
  try {
    const stored: unknown = JSON.parse(sessionStorage.getItem(SCROLL_STORAGE_KEY) ?? '{}');
    if (typeof stored !== 'object' || stored === null) return new Map();
    return new Map(Object.entries(stored).filter((entry): entry is [string, number] => typeof entry[1] === 'number'));
  } catch {
    return new Map();
  }
}

function savePositions(positions: Map<string, number>) {
  try {
    sessionStorage.setItem(SCROLL_STORAGE_KEY, JSON.stringify(Object.fromEntries(positions)));
  } catch {
    // Storage may be unavailable or full.
  }
}

// The scroll position of each history entry, returned to on Back/Forward as
// its page grows to reach it, until reached, the reader scrolls, or a limit.
function useScrollMemory() {
  const location = useLocation();
  const navigationType = useNavigationType();
  const positions = useRef<Map<string, number>>(undefined);
  const key = useRef(location.key);
  const restoring = useRef(false);
  positions.current ??= loadPositions();

  useEffect(() => {
    window.history.scrollRestoration = 'manual';
    const remember = () => {
      if (!restoring.current) positions.current?.set(key.current, window.scrollY);
    };
    const persist = () => {
      if (positions.current) savePositions(positions.current);
    };
    window.addEventListener('scroll', remember, { passive: true });
    window.addEventListener('pagehide', persist);
    return () => {
      window.removeEventListener('scroll', remember);
      window.removeEventListener('pagehide', persist);
    };
  }, []);

  useLayoutEffect(() => {
    key.current = location.key;
    const target = positions.current?.get(location.key);
    if (navigationType !== NavigationType.Pop || target === undefined) {
      restoring.current = false;
      if (!location.hash) window.scrollTo(0, 0);
      return;
    }

    restoring.current = true;
    const observer = new ResizeObserver(() => {
      apply();
    });
    const timer = setTimeout(() => {
      finish();
    }, RESTORE_LIMIT_MS);
    function finish() {
      restoring.current = false;
      observer.disconnect();
      clearTimeout(timer);
      for (const input of INPUTS) window.removeEventListener(input, finish);
    }
    function apply() {
      window.scrollTo(0, target ?? 0);
      if (Math.abs(window.scrollY - (target ?? 0)) < 2) finish();
    }

    for (const input of INPUTS) window.addEventListener(input, finish, { passive: true });
    observer.observe(document.body);
    apply();
    return finish;
  }, [location.key, location.hash, navigationType]);
}

export function RouteContent() {
  const mainRef = useRef<HTMLElement>(null);
  const location = useLocation();
  const navigationType = useNavigationType();
  const graph = /^\/v1\/tx\/[0-9a-f]{64}\/graph\/?$/iu.test(location.pathname);
  useScrollMemory();

  useEffect(() => {
    // Back/Forward returns users to their previous reading position without
    // moving focus back to the top.
    if (navigationType === NavigationType.Pop) return;

    const main = mainRef.current;
    if (!main) return;

    // Anchored transaction rows manage focus when their asynchronous data arrives.
    const target = location.hash
      ? // eslint-disable-next-line unicorn/prefer-query-selector -- Fragment IDs are not CSS selectors.
        document.getElementById(location.hash.slice(1))
      : (main.querySelector<HTMLElement>('h1') ?? main);
    target?.focus({ preventScroll: true });
  }, [location.hash, location.key, navigationType]);

  return (
    <main
      ref={mainRef}
      tabIndex={-1}
      className={
        graph
          ? 'mx-auto min-h-[calc(100vh-4rem)] max-w-[1920px] px-3 py-4 sm:px-5'
          : 'mx-auto min-h-[calc(100vh-4rem)] max-w-7xl px-4 py-8'
      }
    >
      <Outlet />
    </main>
  );
}

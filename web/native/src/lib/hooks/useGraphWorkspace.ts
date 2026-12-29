import { useCallback, useEffect, useLayoutEffect, useReducer, useRef, useState } from 'react';
import { useLocation, useNavigate } from 'react-router-dom';
import {
  defaultGraphView,
  graphHistory,
  loadGraphWorkspace,
  normalizeWorkspace,
  readGraphView,
  saveGraphWorkspace,
  type GraphView,
  type GraphWorkspace,
} from '../graph-workspace';
import { readGraphNodes } from '../utils/transaction-graph';
import { transactionGraphPath } from '../utils/routes';

function workspaceFromHash(root: string, hash: string): GraphWorkspace {
  return {
    ids: readGraphNodes(root, hash).ids,
    view: readGraphView(hash) ?? defaultGraphView(root),
  };
}

export function useGraphWorkspace(root: string, endpoint: string) {
  const location = useLocation();
  const navigate = useNavigate();
  const [history, dispatch] = useReducer(graphHistory, undefined, () => {
    const local = location.hash ? undefined : loadGraphWorkspace(endpoint, root);
    const present = local ?? normalizeWorkspace(root, workspaceFromHash(root, location.hash));
    return { present, past: [], future: [] };
  });
  const [storageError, setStorageError] = useState(false);
  const state = history.present;
  const latest = useRef(state);
  useLayoutEffect(() => {
    latest.current = state;
  }, [state]);
  const lastHash = useRef(location.hash);
  const ownHash = useRef(location.hash);
  const change = useCallback(
    (update: (state: GraphWorkspace) => GraphWorkspace, record = true) => {
      const next = normalizeWorkspace(root, update(latest.current));
      latest.current = next;
      dispatch({ type: record ? 'edit' : 'sync', next });
    },
    [root]
  );
  const view = useCallback(
    (patch: Partial<GraphView>, record = true) => {
      change((current) => ({ ...current, view: { ...current.view, ...patch } }), record);
    },
    [change]
  );
  useEffect(() => {
    if (location.hash === lastHash.current) return;
    lastHash.current = location.hash;
    if (location.hash === ownHash.current) return;
    change(() => workspaceFromHash(root, location.hash));
  }, [location.hash, root, change]);
  useEffect(() => {
    // Debounce pointer-driven viewport changes; persist the last view on unmount too.
    const save = () => {
      setStorageError(!saveGraphWorkspace(endpoint, root, latest.current));
      const [pathname, fragment] = transactionGraphPath(
        root,
        latest.current.ids,
        latest.current.view
      ).split('#');
      const hash = fragment ? `#${fragment}` : '';
      ownHash.current = hash;
      if (hash !== lastHash.current) {
        lastHash.current = hash;
        void navigate(
          { pathname, search: location.search, hash },
          { replace: true, preventScrollReset: true }
        );
      }
    };
    const timer = setTimeout(save, 250);
    return () => {
      clearTimeout(timer);
    };
  }, [state, root, endpoint, navigate, location.search]);
  useEffect(
    () => () => {
      saveGraphWorkspace(endpoint, root, latest.current);
    },
    [endpoint, root]
  );
  return {
    state,
    change,
    view,
    storageError,
    canUndo: history.past.length > 0,
    canRedo: history.future.length > 0,
    undo: () => {
      dispatch({ type: 'undo' });
    },
    redo: () => {
      dispatch({ type: 'redo' });
    },
  };
}

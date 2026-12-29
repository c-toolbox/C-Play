<script lang="ts">
  import { onMount } from 'svelte';

  let { close }: { close: () => void } = $props();
  const modes = { laser: 'Laser', ring: 'Highlight', draw: 'Draw' } as const;
  type Mode = keyof typeof modes;
  type Point = [number, number];
  let dialog: HTMLDialogElement;
  let pad: SVGSVGElement;
  let mode = $state<Mode>('laser');
  let points = $state<Point[]>([]);
  let failed = $state(false);
  let pointer: number | null = null;
  let expire: ReturnType<typeof setTimeout>;
  let dirty = false;
  let busy = false;
  let lastSent = 0;

  // Serialize updates so a late move cannot undo a release. Drop intermediate
  // positions on slower networks, keeping the complete latest stroke.
  async function send() {
    if (busy) return;
    busy = true;
    do {
      dirty = false;
      lastSent = performance.now();
      const body = JSON.stringify({ mode: points.length ? mode : 'off', points });
      try {
        const response = await fetch('/layerview_pointer', {
          method: 'POST', headers: { 'Content-Type': 'application/json' },
          body, keepalive: true, signal: AbortSignal.timeout(1500),
        });
        failed = !response.ok;
      } catch {
        failed = true;
      }
    } while (dirty && pointer === null);
    busy = false;
  }

  function clear() {
    clearTimeout(expire);
    pointer = null;
    points = [];
    dirty = true;
    void send();
  }

  function move(event: PointerEvent) {
    if (pointer !== event.pointerId) return;
    const rect = pad.getBoundingClientRect();
    const x = ((event.clientX - rect.left) / rect.width - 0.5) * 1000;
    const y = ((event.clientY - rect.top) / rect.height - 0.5) * 1000;
    const scale = Math.max(1, Math.hypot(x, y) / 500);
    const p: Point = [Math.round(500 + x / scale), Math.round(500 + y / scale)];
    if (mode === 'draw') {
      const prev = points.at(-1);
      if (prev && Math.hypot(prev[0] - p[0], prev[1] - p[1]) < 3) return;
      if (points.length === 256) points = points.filter((_, i) => i % 2 === 0);
      points.push(p);
    } else points = [p];
    dirty = true;
  }

  function start(event: PointerEvent) {
    if (pointer !== null || event.button !== 0) return;
    clearTimeout(expire);
    pointer = event.pointerId;
    pad.setPointerCapture(pointer);
    points = [];
    move(event);
    void send();
  }

  function finish(event: PointerEvent) {
    if (pointer !== event.pointerId) return;
    if (mode !== 'draw' || event.type !== 'pointerup') return clear();
    move(event);
    pointer = null;
    dirty = true;
    void send();
    expire = setTimeout(clear, 6000);
  }

  function stop() {
    if (points.length) clear();
  }

  onMount(() => {
    dialog.showModal();
    const timer = setInterval(() => {
      if (dirty || (pointer !== null && performance.now() - lastSent > 300)) void send();
    }, 33);
    return () => {
      clearInterval(timer);
      stop();
    };
  });
</script>

<svelte:window onblur={stop} onpagehide={stop} />
<svelte:document onvisibilitychange={() => document.hidden && stop()} />

<dialog bind:this={dialog} onclose={close} aria-label="Dome pointer">
  <header>
    <strong>Dome pointer</strong>
    <span role="status" class:failed>{failed ? 'Send failed' : 'Live output'}</span>
    <button onclick={() => dialog.close()}>Done</button>
  </header>
  <div class="surface">
    <svg bind:this={pad} viewBox="0 0 1000 1000" role="application" aria-label="Dome pointing surface"
      onpointerdown={start} onpointermove={move} onpointerup={finish}
      onpointercancel={finish} onlostpointercapture={finish}>
      <circle cx="500" cy="500" r="497" fill="var(--frame)" stroke="var(--grid-strong)" stroke-width="5" />
      <g fill="none" stroke="var(--grid-strong)" stroke-width="2">
        {#each [166, 333] as r}
          <circle cx="500" cy="500" {r} />
        {/each}
        {#each [0, 30, 60, 90, 120, 150] as angle}
          <path d="M500 4 V996" transform={`rotate(${angle} 500 500)`} />
        {/each}
      </g>
      <g fill="#b9c4d2" font-size="32" text-anchor="middle">
        <text x="500" y="67">Back</text><text x="500" y="958">Front</text>
        <text x="65" y="510">Left</text><text x="932" y="510">Right</text>
      </g>
      {#if points.length}
        {@const [x, y] = points[0]}
        {#if mode === 'laser'}
          <circle cx={x} cy={y} r="14" fill="white" stroke="#ff274d" stroke-width="12" />
        {:else if mode === 'ring'}
          <circle cx={x} cy={y} r="50" fill="none" stroke="#ffda44" stroke-width="6" />
        {:else}
          <circle cx={x} cy={y} r="3" fill="#ffda44" />
          <polyline points={points.join(' ')} fill="none" stroke="#ffda44" stroke-width="6" stroke-linecap="round" stroke-linejoin="round" />
        {/if}
      {/if}
    </svg>
  </div>
  <p>{mode === 'draw' ? 'Draw a stroke. It clears after 6 seconds.' : 'Press and drag to point. Release to hide.'}</p>
  <footer>
    {#each Object.keys(modes) as key}
      {@const tool = key as Mode}
      <button aria-pressed={mode === tool} onclick={() => { stop(); mode = tool; }}>{modes[tool]}</button>
    {/each}
    <button onclick={clear}>Clear</button>
  </footer>
</dialog>

<style>
  dialog {
    width: min(96vw, 52rem);
    height: min(95dvh, 60rem);
    max-width: none;
    max-height: none;
    background: var(--surface);
    color: var(--text);
    border: 1px solid var(--border);
    border-radius: var(--radius);
    padding: clamp(0.5rem, 2vw, 1.25rem);
  }
  dialog[open] { display: grid; grid-template-rows: auto minmax(0, 1fr) auto auto; gap: 0.6rem; }
  dialog::backdrop { background: rgb(0 0 0 / 0.8); }
  header, footer { display: flex; align-items: center; gap: 0.4rem; }
  span { font-size: 0.8rem; color: var(--warn); margin-right: auto; }
  .failed { color: var(--danger); }
  .surface { container-type: size; display: grid; place-items: center; }
  svg {
    display: block;
    width: min(100cqw, 100cqh);
    height: min(100cqw, 100cqh);
    touch-action: none;
    user-select: none;
    cursor: crosshair;
    border-radius: 50%;
  }
  p { color: var(--text-muted); text-align: center; margin: 0; font-size: 0.9rem; }
  button { padding: 0.6rem 0.3rem; min-height: 44px; }
  header button { padding-inline: 0.7rem; }
  footer button { flex: 1; }
  button[aria-pressed='true'] { background: var(--accent); color: var(--accent-text); }
</style>

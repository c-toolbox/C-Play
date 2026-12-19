<script lang="ts">
  import { api, type SectionInfo } from '../lib/api';
  import { formatTime } from '../lib/time';

  interface Props {
    /** Seconds, 0 when not known. */
    duration: number;
    sections: SectionInfo[];
    /** Where C-Play plays, null when it plays another item. */
    playhead: number | null;
    /** Where the cue starts, null for none. */
    marker?: number | null;
    /** Section to highlight, -1 for none. */
    active: number;
    /** Colours of the on air item or of the cue. */
    variant: 'live' | 'cue';
    disabled?: boolean;
    /** Released at a position (seconds). */
    onseek?: (seconds: number) => void;
    /** Dragged over a position (seconds), before it is released. */
    onscrub?: (seconds: number) => void;
    /** Playlist item (-1: the loaded file) to show seek preview pictures of, null for none. */
    previewItem?: number | null;
    /** Changes with the file of previewItem, so the browser does not show pictures of another file. */
    previewKey?: string;
  }

  let {
    duration,
    sections,
    playhead,
    marker = null,
    active,
    variant,
    disabled = false,
    onseek,
    onscrub,
    previewItem = null,
    previewKey = '',
  }: Props = $props();

  let bar: HTMLElement | undefined = $state();
  // Position under the pointer while dragging.
  let dragging = $state<number | null>(null);

  const length = $derived(duration > 0 ? duration : Math.max(0, ...sections.map((section) => section.end)));
  const percent = (seconds: number) => `${Math.min(100, Math.max(0, (seconds / length) * 100))}%`;

  function timeAt(event: PointerEvent) {
    const rect = bar!.getBoundingClientRect();
    return Math.min(length, Math.max(0, ((event.clientX - rect.left) / rect.width) * length));
  }

  // Seek preview: a picture of the file where the mouse hovers or the bar is dragged.
  const PREVIEW_WIDTH = 224;
  // Position under the mouse while hovering (not dragging).
  let hover = $state<number | null>(null);
  let pointerX = $state(0);
  let popup: HTMLElement | undefined = $state();
  let popupHeight = $state(0);
  // The picture shown, and the one wanted next (one request at a time, the newest wins). The box
  // keeps its size and the last picture while the next one loads, so it never jumps or blinks.
  let shownSrc = $state<string | null>(null);
  let wantedSrc: string | null = null;
  let loading = $state(false);
  // Loading for a while (not a cached picture): the picture dims and the box shows it is busy.
  let slow = $state(false);
  let slowTimer: ReturnType<typeof setTimeout> | undefined;
  // The wanted picture could not be made (not a video ffmpeg reads, or no ffmpeg).
  let missing = $state(false);
  // Width / height of the pictures of the file, known once one is loaded.
  let aspect = $state(16 / 9);

  const previewTime = $derived(dragging ?? hover);
  const previewOn = $derived(previewItem !== null && !disabled && length > 0);

  function previewUrl(seconds: number) {
    const rect = bar!.getBoundingClientRect();
    // Rounded to a pixel of the bar (at least a quarter second): the same spot, the same picture.
    const step = Math.max(0.25, length / Math.max(1, rect.width));
    const position = Math.min(Math.max(0, Math.round(seconds / step) * step), Math.max(0, length - 0.1));
    const width = Math.round(PREVIEW_WIDTH * (window.devicePixelRatio || 1));
    return api.thumbnailUrl(previewItem ?? -1, position, width, previewKey);
  }

  function setLoading(value: boolean) {
    loading = value;
    clearTimeout(slowTimer);
    slow = false;
    if (value) slowTimer = setTimeout(() => (slow = loading), 200);
  }

  function loadNext() {
    if (loading || !wantedSrc || wantedSrc === shownSrc) return;
    const src = wantedSrc;
    setLoading(true);
    const image = new Image();
    image.onload = () => {
      if (image.naturalWidth > 0 && image.naturalHeight > 0) aspect = image.naturalWidth / image.naturalHeight;
      shownSrc = src; // from the browser cache now
      missing = false;
      setLoading(false);
      loadNext();
    };
    image.onerror = () => {
      // No picture there (204).
      if (src === wantedSrc) missing = true;
      setLoading(false);
      loadNext();
    };
    image.src = src;
  }

  $effect(() => {
    if (!previewOn || previewTime === null || !bar) return;
    wantedSrc = previewUrl(previewTime);
    loadNext();
  });

  // Another file: no picture of the one before.
  $effect(() => {
    void previewItem;
    void previewKey;
    shownSrc = null;
    wantedSrc = null;
    missing = false;
  });

  $effect(() => () => clearTimeout(slowTimer));

  // Fixed, so the scrolling column does not cut it off; above the bar, or below near the top.
  const popupStyle = $derived.by(() => {
    if (!bar || previewTime === null) return '';
    const rect = bar.getBoundingClientRect();
    const half = (popup?.offsetWidth ?? PREVIEW_WIDTH) / 2 + 4;
    const left = Math.min(Math.max(pointerX, half), window.innerWidth - half);
    const above = rect.top - popupHeight - 8;
    const top = above >= 4 ? above : rect.bottom + 8;
    return `left: ${left}px; top: ${top}px;`;
  });

  function onpointerleave() {
    hover = null;
  }

  function onpointerdown(event: PointerEvent) {
    if (disabled || !length || event.button !== 0) return;
    bar!.setPointerCapture(event.pointerId);
    dragging = timeAt(event);
    onscrub?.(dragging);
  }

  function onpointermove(event: PointerEvent) {
    pointerX = event.clientX;
    if (dragging === null) {
      // Hovering: a mouse or pen, not a finger (a touch moves only while it drags).
      hover = !disabled && length && event.pointerType !== 'touch' ? timeAt(event) : null;
      return;
    }
    dragging = timeAt(event);
    onscrub?.(dragging);
  }

  function onpointerup() {
    if (dragging === null) return;
    const seconds = dragging;
    dragging = null;
    onseek?.(seconds);
  }

  function onkeydown(event: KeyboardEvent) {
    if (disabled || !length) return;
    const from = marker ?? playhead ?? 0;
    const step = event.shiftKey ? 30 : 5;
    if (event.key === 'ArrowLeft' || event.key === 'ArrowRight') {
      // Leaves the arrow keys of the page (sections) alone.
      event.preventDefault();
      event.stopPropagation();
      onseek?.(Math.min(length, Math.max(0, from + (event.key === 'ArrowLeft' ? -step : step))));
    }
  }
</script>

<div class="timeline {variant}" class:disabled={disabled || !length}>
  <div
    class="bar"
    bind:this={bar}
    role="slider"
    tabindex={disabled || !length ? -1 : 0}
    aria-label={variant === 'live' ? 'On air position' : 'Cue position'}
    aria-valuemin={0}
    aria-valuemax={Math.round(length)}
    aria-valuenow={Math.round(dragging ?? marker ?? playhead ?? 0)}
    aria-valuetext={formatTime(dragging ?? marker ?? playhead ?? 0)}
    {onpointerdown}
    {onpointermove}
    {onpointerup}
    onpointercancel={() => (dragging = null)}
    {onpointerleave}
    {onkeydown}
  >
    {#if length}
      {#each sections as section (section.index)}
        <span
          class="section"
          class:active={section.index === active}
          style:left={percent(section.start)}
          style:width="calc({percent(section.end)} - {percent(section.start)})"
          title="{section.title} ({formatTime(section.start)}–{formatTime(section.end)})"
        >
          <span class="section-title">{section.title}</span>
        </span>
      {/each}
      {#if playhead !== null}
        <span class="progress" style:width={percent(playhead)}></span>
        <span class="head playhead" style:left={percent(playhead)}></span>
      {/if}
      {#if marker !== null}<span class="head marker" style:left={percent(marker)}></span>{/if}
      {#if dragging !== null}
        <span class="head drag" style:left={percent(dragging)}><span class="drag-time">{formatTime(dragging)}</span></span>
      {/if}
    {:else}
      <span class="unknown">Length known once C-Play has loaded the file</span>
    {/if}
  </div>
  {#if previewOn && previewTime !== null}
    <div class="preview" bind:this={popup} bind:offsetHeight={popupHeight} style={popupStyle} aria-hidden="true">
      <div class="preview-picture" style:aspect-ratio={aspect}>
        {#if shownSrc}<img src={shownSrc} alt="" class:dim={slow} />{/if}
        {#if slow}
          <span class="spinner"></span>
        {:else if missing && !shownSrc}
          <span class="preview-none">No preview</span>
        {/if}
      </div>
      <span class="preview-time">{formatTime(previewTime)}</span>
    </div>
  {/if}
  <div class="scale">
    <span>00:00</span>
    <span>{length ? formatTime(length) : '--:--'}</span>
  </div>
</div>

<style>
  .timeline {
    display: flex;
    flex-direction: column;
    gap: 0.25rem;
    --tone: var(--accent);
  }
  .timeline.cue {
    --tone: var(--next);
  }
  .bar {
    position: relative;
    height: 3.25rem;
    border-radius: 8px;
    background: var(--frame);
    border: 1px solid var(--border);
    overflow: hidden;
    cursor: pointer;
    touch-action: none;
    user-select: none;
  }
  .disabled .bar {
    cursor: default;
  }
  .bar:focus-visible {
    outline: 2px solid var(--tone);
    outline-offset: 2px;
  }
  .section {
    position: absolute;
    top: 0.35rem;
    bottom: 0.35rem;
    border-radius: 5px;
    background: rgb(255 255 255 / 0.1);
    border: 1px solid rgb(255 255 255 / 0.18);
    overflow: hidden;
    display: flex;
    align-items: center;
    pointer-events: none;
  }
  .section.active {
    background: color-mix(in srgb, var(--tone) 35%, transparent);
    border-color: var(--tone);
  }
  .section-title {
    padding: 0 0.4rem;
    font-size: 0.75rem;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    /* The bar stays dark in both themes. */
    color: #e6e9ef;
  }
  .progress {
    position: absolute;
    left: 0;
    top: 0;
    bottom: 0;
    background: color-mix(in srgb, var(--accent) 18%, transparent);
    pointer-events: none;
  }
  .head {
    position: absolute;
    top: 0;
    bottom: 0;
    width: 3px;
    margin-left: -1px;
    pointer-events: none;
  }
  .playhead {
    background: var(--accent);
  }
  .marker {
    background: var(--next);
    width: 4px;
  }
  .marker::before {
    content: '';
    position: absolute;
    top: 0;
    left: -5px;
    border: 7px solid transparent;
    border-top-color: var(--next);
  }
  .drag {
    background: #fff;
  }
  .drag-time {
    position: absolute;
    bottom: 0.2rem;
    left: 0.4rem;
    font-size: 0.75rem;
    font-variant-numeric: tabular-nums;
    padding: 0.05rem 0.3rem;
    border-radius: 4px;
    background: rgb(0 0 0 / 0.75);
    color: #fff;
    white-space: nowrap;
  }
  .unknown {
    position: absolute;
    inset: 0;
    display: grid;
    place-items: center;
    font-size: 0.85rem;
    color: #9aa1ad;
  }
  .preview {
    position: fixed;
    z-index: 50;
    transform: translateX(-50%);
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 0.25rem;
    padding: 0.3rem;
    border-radius: 8px;
    background: rgb(0 0 0 / 0.85);
    border: 1px solid var(--tone);
    pointer-events: none;
  }
  .preview-picture {
    position: relative;
    width: 224px;
    border-radius: 4px;
    overflow: hidden;
    background: #000;
    display: grid;
    place-items: center;
  }
  .preview-picture img {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    object-fit: contain;
    transition: opacity 0.15s;
  }
  .preview-picture img.dim {
    opacity: 0.5;
  }
  .spinner {
    position: relative;
    width: 1.75rem;
    height: 1.75rem;
    border-radius: 50%;
    border: 3px solid rgb(255 255 255 / 0.25);
    border-top-color: #fff;
    animation: spin 0.8s linear infinite;
  }
  @keyframes spin {
    to {
      transform: rotate(360deg);
    }
  }
  .preview-none {
    position: relative;
    font-size: 0.8rem;
    color: #c8ccd4;
  }
  .preview-time {
    font-size: 0.8rem;
    font-variant-numeric: tabular-nums;
    color: #fff;
  }
  .scale {
    display: flex;
    justify-content: space-between;
    font-size: 0.75rem;
    color: var(--text-muted);
    font-variant-numeric: tabular-nums;
  }
</style>

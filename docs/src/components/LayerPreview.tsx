import React, {useState} from 'react';
import Saturn from '@site/static/assets/diagrams/saturn.svg';
import styles from './LayerPreview.module.css';

export default function LayerPreview(): React.JSX.Element {
  const [media, setMedia] = useState(40);
  const [bannerOnTop, setBannerOnTop] = useState(false);
  const [visible, setVisible] = useState({
    frame: true, front: true, slide: true, back: true, background: true,
  });

  function toggle(key: keyof typeof visible, label: string) {
    return (
      <label>
        <input type="checkbox" checked={visible[key]}
          onChange={() => setVisible({...visible, [key]: !visible[key]})} />
        {label}
      </label>
    );
  }

  const back = visible.back ? 100 - media : 0;
  const layers = {
    '--frame': Number(visible.frame),
    '--front': Number(visible.front),
    '--slide': Number(visible.slide),
    '--banner-on-top': Number(bannerOnTop),
    '--video': media / 100,
    '--back': back / 100,
    '--background': Number(visible.background),
  } as React.CSSProperties;

  return (
    <div className={styles.preview} role="group" aria-label="Try the render order">
      <div className={styles.controls}>
        {toggle('frame', 'Foreground frame')}
        {toggle('front', 'Master Front logo')}
        {toggle('slide', 'Slide layers')}
        <div className={styles.rows}>
          <ol>
            <li>{bannerOnTop ? 'Banner' : 'Title'}</li>
            <li>{bannerOnTop ? 'Title' : 'Banner'}</li>
          </ol>
          <button type="button" className="button button--secondary button--sm"
            disabled={!visible.slide} onClick={() => setBannerOnTop(!bannerOnTop)}>
            Swap rows
          </button>
        </div>
        <label className={styles.slider}>
          Main video {media}%
          <input type="range" min="0" max="100" value={media} aria-label="Main video visibility"
            aria-valuetext={media + '%'} onChange={event => setMedia(Number(event.target.value))} />
        </label>
        {toggle('back', 'Master Back ' + back + '%')}
        {toggle('background', 'Background sky')}
      </div>
      <div className={styles.output}>
        <Saturn style={layers} aria-hidden="true" />
        <div role="status">
          {!visible.slide ? 'Slide layers hidden.' : bannerOnTop
            ? 'The banner covers the title.' : 'The title appears over the banner.'}
          {' '}The constellation is {back ? 'at ' + back + '% visibility.' : 'hidden.'}
        </div>
      </div>
    </div>
  );
}

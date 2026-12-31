import { render, screen } from '@testing-library/preact';
import { describe, expect, it } from 'vitest';
import LiveWaiting, { LiveStale } from '../LiveWaiting';

// A page refused for the device's live-page limit names the limit the device
// gave (3 on the classic ESP32, 8 on the ESP32-S3-ETH).
describe('too many pages hint', () => {
  it('names the limit the device gave', () => {
    render(<LiveWaiting tooMany pageLimit={8} />);
    expect(screen.getByText(/^8 pages at a time get live values/)).toBeTruthy();
  });

  it('says the slots are taken when no limit was named', () => {
    render(<LiveWaiting tooMany />);
    expect(screen.getByText(/^All live page slots are taken/)).toBeTruthy();
  });

  it('names it on a stale page too', () => {
    render(
      <LiveStale tooMany pageLimit={3}>
        <p>page</p>
      </LiveStale>,
    );
    expect(screen.getByText(/3 pages at a time get live values/)).toBeTruthy();
  });
});

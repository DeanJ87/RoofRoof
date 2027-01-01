import { describe, expect, it } from 'vitest';
import { boardHasEthernet, isS3, presetPins, suggestedPreset, withPreset } from '../pinsView';
import { presetChoices } from '../../components/pins/PinFields';
import { DEVKIT_PINS, S3_PINS, pinsDocumentFor, s3PinsDocument } from '../../mocks/pins';
import { configSchema } from '../../validation/configSchema';
import { mockConfig } from '../../mocks/config';

// Spec 054: the ESP32-S3-ETH's firmware lists only its own board and preset,
// and the Pins page and setup wizard offer only those.

describe('pins on the ESP32-S3-ETH', () => {
  it('knows the S3 firmware by the document chip; older documents are the classic ESP32', () => {
    expect(isS3(s3PinsDocument())).toBe(true);
    expect(isS3(pinsDocumentFor('devkit'))).toBe(false);
    expect(isS3(null)).toBe(false);
  });

  it('offers the carrier v2 preset and Custom only, suggested for a new device', () => {
    const doc = s3PinsDocument(true);
    const choices = presetChoices(doc, true);
    expect(choices.map((c) => c.value)).toEqual(['s3eth-carrier-v2', 'custom']);
    expect(choices[0].badge).toBeDefined();
    expect(suggestedPreset(doc)).toBe('s3eth-carrier-v2');
    // The classic firmware still offers its two boards' presets.
    expect(presetChoices(pinsDocumentFor('devkit'), false).map((c) => c.value)).toEqual(['devkit', 'wt32-carrier-v1', 'custom']);
  });

  it('takes the preset from the device and starts Custom on the S3 board', () => {
    const doc = s3PinsDocument(true);
    const unset = { ...S3_PINS, preset: 'unset' as const };
    expect(presetPins(doc, 's3eth-carrier-v2')).toEqual(S3_PINS);
    expect(withPreset(doc, unset, 's3eth-carrier-v2')).toEqual(S3_PINS);
    const custom = withPreset(doc, { ...DEVKIT_PINS, preset: 'unset' }, 'custom');
    expect(custom.board).toBe('esp32-s3-eth');
    expect(custom.preset).toBe('custom');
  });

  it('has Ethernet', () => {
    expect(boardHasEthernet('esp32-s3-eth')).toBe(true);
    expect(boardHasEthernet('wt32-eth01')).toBe(true);
    expect(boardHasEthernet('esp32-devkit')).toBe(false);
  });

  it('accepts the S3 settings and the status LED range', () => {
    const ok = configSchema.safeParse({
      ...mockConfig,
      pins: S3_PINS,
      analog: { ...mockConfig.analog, preset: 's3eth-carrier-v2' },
      ui: { confirmOpenClose: false, statusLedPercent: 15 },
    });
    expect(ok.success).toBe(true);
    expect(configSchema.safeParse({ ...mockConfig, ui: { confirmOpenClose: false, statusLedPercent: 16 } }).success).toBe(false);
    expect(configSchema.safeParse({ ...mockConfig, ui: { confirmOpenClose: false, statusLedPercent: -1 } }).success).toBe(false);
    // Older firmware has no status LED setting.
    expect(configSchema.safeParse({ ...mockConfig, ui: { confirmOpenClose: false } }).success).toBe(true);
  });
});

import { describe, it, expect } from 'vitest';
import { http, HttpResponse } from 'msw';
import { fireEvent, render, screen, waitFor, within } from '@testing-library/preact';
import Settings from '../Settings';
import { server } from '../../test/mswServer';
import { mockConfig } from '../../mocks/config';
import { alertsConfigSchema } from '../../validation/alertsSchema';
import { EVENT_VARS } from '../settings/alertVariables';
import { defaultText, soundOptions } from '../settings/alertsShared';
import { mergeAlertsConfig } from '../settings/defaults';
import { evaluate, viewOf } from '../../lib/settingsDeps';
import type { AlertEventKey, Config } from '../../types';

// The roof's alert events on Settings > Alerts (spec 007). Owner decision
// 2026-12-31: every level for every event (the test box alert up to Urgent),
// and alerts off means off: every row, critical ones included, follows the
// master switch.

const ROOF_KEYS: AlertEventKey[] = [
  'mount_not_parked',
  'roof_not_closed',
  'needs_person',
  'move_fault',
  'supply_low',
  'unsafe_closing',
  'roof_closed',
  'safety_lost',
  'nina_lost',
  'daylight_open',
  'daylight_closed',
  'daylight_unknown',
];

const options = (select: HTMLSelectElement) => Array.from(select.options).map((o) => o.value);

describe('Roof alert events', () => {
  it('shows a row for every roof event, each with every level (the test box: up to Urgent)', async () => {
    window.history.replaceState(null, '', '/settings?tab=alerts');
    render(<Settings />);
    await screen.findByLabelText("The mount doesn't park: level");
    for (const key of ROOF_KEYS) expect(document.querySelector(`[data-event="${key}"]`)).not.toBeNull();
    const all = ['0', '1', '2', '3', '4'];
    expect(options(screen.getByLabelText("The mount doesn't park: level") as HTMLSelectElement)).toEqual(all);
    expect(options(screen.getByLabelText("The roof doesn't close: level") as HTMLSelectElement)).toEqual(all);
    expect(options(screen.getByLabelText('The roof needs a person: level') as HTMLSelectElement)).toEqual(all);
    expect(options(screen.getByLabelText('The roof faults: level') as HTMLSelectElement)).toEqual(all);
    expect(options(screen.getByLabelText('A test box bypass starts: level') as HTMLSelectElement)).toEqual(['0', '1', '2', '3']);
  });

  it('greys out the critical rows with the rest while alerts are off', async () => {
    server.use(http.get('/api/config', () => HttpResponse.json({ ...mockConfig, alerts: { ...mockConfig.alerts, enabled: false } })));
    window.history.replaceState(null, '', '/settings?tab=alerts');
    render(<Settings />);
    const critical = (await screen.findByLabelText("The mount doesn't park: level")) as HTMLSelectElement;
    expect(critical.closest('fieldset')?.disabled).toBe(true);
    expect((screen.getByLabelText('The roof faults: level') as HTMLSelectElement).closest('fieldset')?.disabled).toBe(true);
  });

  it('saves any level for a critical event', async () => {
    let saved: any = null;
    server.use(
      http.get('/api/config', () => HttpResponse.json({ ...mockConfig, alerts: { ...mockConfig.alerts, enabled: true } })),
      http.post('/api/config', async ({ request }) => {
        saved = await request.json();
        return HttpResponse.json({ success: true });
      }),
    );
    window.history.replaceState(null, '', '/settings?tab=alerts');
    render(<Settings />);
    const critical = (await screen.findByLabelText('The roof needs a person: level')) as HTMLSelectElement;
    const row = document.querySelector('[data-event="needs_person"]') as HTMLElement;
    expect(within(row).getByRole('button', { name: 'Text' })).not.toBeDisabled();
    fireEvent.change(critical, { target: { value: '1' } });
    fireEvent.click(screen.getByRole('button', { name: /save/i }));
    await waitFor(() => expect(saved).not.toBeNull());
    expect(saved.alerts.events.needs_person).toMatchObject({ level: 1 });
  });

  it('accepts every level and sound for the critical events; the test box alert is at most Urgent', () => {
    const alerts = mergeAlertsConfig(mockConfig.alerts);
    const withLevel = (key: AlertEventKey, level: number) =>
      alertsConfigSchema.safeParse({ ...alerts, events: { ...alerts.events, [key]: { level, sound: '' } } }).success;
    for (const key of ['mount_not_parked', 'roof_not_closed', 'needs_person', 'move_fault'] as const)
      for (const level of [0, 1, 2, 3, 4]) expect(withLevel(key, level)).toBe(true);
    expect(withLevel('test_box', 0)).toBe(true);
    expect(withLevel('test_box', 3)).toBe(true);
    expect(withLevel('test_box', 4)).toBe(false);
    const withSound = (key: AlertEventKey, sound: string) =>
      alertsConfigSchema.safeParse({ ...alerts, events: { ...alerts.events, [key]: { level: 4, sound } } }).success;
    expect(withSound('mount_not_parked', 'none')).toBe(true);
    expect(withSound('roof_not_closed', 'vibrate')).toBe(true);
    expect(soundOptions('', 'Default').map((o) => o.value)).toContain('none');
  });

  it('offers {reason} for every roof event and the built-in wording as the placeholder', () => {
    for (const key of ROOF_KEYS) {
      expect(EVENT_VARS[key]).toContain('reason');
      expect(defaultText(key).title.length).toBeGreaterThan(0);
    }
    expect(EVENT_VARS.mount_not_parked).toEqual(['reason', 'limit', 'details']);
    expect(defaultText('move_fault').message).toContain('{reason}');
  });

  it('has the daylight events: variables, wording and defaults (spec 013)', () => {
    expect(EVENT_VARS.daylight_open).toEqual(['reason', 'action']);
    expect(EVENT_VARS.daylight_closed).toEqual(['reason']);
    expect(EVENT_VARS.daylight_unknown).toEqual(['reason']);
    expect(defaultText('daylight_open')).toEqual({
      title: 'Roof open in daylight',
      message: "The sun is up and the roof isn't closed. {action} Sun: {reason}",
    });
    expect(defaultText('daylight_closed').title).toBe('Roof closed after daylight');
    expect(defaultText('daylight_unknown').title).toBe('Daylight check not working');
    const events = mergeAlertsConfig(undefined).events;
    expect(events.daylight_open.level).toBe(3);
    expect(events.daylight_closed.level).toBe(2);
    expect(events.daylight_unknown.level).toBe(2);
  });

  it('has the N.I.N.A. lost event: variables, wording and default (spec 027)', () => {
    expect(EVENT_VARS.nina_lost).toEqual(['reason']);
    expect(defaultText('nina_lost')).toEqual({
      title: 'N.I.N.A. not reachable',
      message: "N.I.N.A. can't be reached, so the park counts as not confirmed. {reason}",
    });
    expect(mergeAlertsConfig(undefined).events.nina_lost.level).toBe(2);
  });

  it('has the needs-a-person event: critical, wake me by default, the close sequence wording (spec 030)', () => {
    expect(EVENT_VARS.needs_person).toEqual(['reason', 'limit', 'details']);
    expect(defaultText('needs_person')).toEqual({ title: 'Roof needs a person', message: '{details}' });
    expect(mergeAlertsConfig(undefined).events.needs_person.level).toBe(4);
  });

  it('waits on alerts first, then on daylight, for the daylight events', () => {
    const facts = { wifiConnected: true, mqttConnected: true, clockSet: true, alpacaDevices: 1 };
    const withAlerts = { ...mockConfig, alerts: mergeAlertsConfig({ ...mockConfig.alerts, enabled: true }) };
    const off = viewOf(evaluate({ ...withAlerts, daylight: { mode: 'off', sunAltitudeDeg: 0 } }, facts));
    expect(off.get('alerts.events.daylight_open.level')).toMatchObject({ id: 'D-44', state: 'inactive', reason: 'daylight-off' });
    const noAlerts = viewOf(
      evaluate(
        {
          ...mockConfig,
          alerts: mergeAlertsConfig({ ...mockConfig.alerts, enabled: false }),
          daylight: { mode: 'off', sunAltitudeDeg: 0 },
        },
        facts,
      ),
    );
    expect(noAlerts.get('alerts.events.daylight_open.level')).toMatchObject({ id: 'D-04', reason: 'alerts-off' });
    const on = viewOf(evaluate({ ...withAlerts, daylight: { mode: 'close', sunAltitudeDeg: 0 } }, facts));
    expect(on.get('alerts.events.daylight_closed.level').state).toBe('active');
  });

  it('lists every roof level under alerts on, the critical ones too (alerts off means off)', () => {
    const config: Config = { ...mockConfig, alerts: mergeAlertsConfig({ ...mockConfig.alerts, enabled: false }) };
    const view = viewOf(evaluate(config, { wifiConnected: true, mqttConnected: true, clockSet: true, alpacaDevices: 1 }));
    for (const key of [
      'mount_not_parked',
      'roof_not_closed',
      'needs_person',
      'move_fault',
      'supply_low',
      'unsafe_closing',
      'roof_closed',
      'safety_lost',
      'nina_lost',
    ])
      expect(view.get(`alerts.events.${key}.level`)).toMatchObject({ id: 'D-04', state: 'inactive', reason: 'alerts-off' });
  });
});

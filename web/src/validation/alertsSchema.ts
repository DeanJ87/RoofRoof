import { z } from 'zod';
import { t } from '../i18n';
import { parseHttpUrl } from '../lib/netAddress';

// Alerts settings (split from configSchema.ts to keep files short).

type EventSettings = Record<string, { level: number; sound: string } | undefined>;

// Every level for every event, the critical ones included (owner decision
// 2026-12-31). Spec 022: the test box alert is never wake me.
const checkTestBoxEvent = (events: EventSettings, ctx: z.RefinementCtx) => {
  const event = events.test_box;
  if (event && event.level > 3)
    ctx.addIssue({ code: 'custom', path: ['events', 'test_box', 'level'], message: t('validation.configSchema.testBoxAlertAtMostUrgent') });
};

export const alertsConfigSchema = z
  .object({
    enabled: z.boolean(),
    events: z.record(
      z.string(),
      z.object({
        level: z.number().int().min(0).max(4),
        sound: z
          .string()
          .max(32)
          .regex(/^[a-z0-9_-]*$/i, t('validation.configSchema.notAPushoverSoundName')),
        title: z.string().max(80, t('validation.configSchema.titlesAreUpTo80')).optional(),
        message: z.string().max(240, t('validation.configSchema.messagesAreUpTo240')).optional(),
      }),
    ),
    sendMode: z.enum(['any', 'whileConnected']),
    clientSilentSeconds: z
      .number()
      .int()
      .min(30, t('validation.configSchema.atLeast30Seconds'))
      .max(3600, t('validation.configSchema.atMost60Minutes')),
    cooldownSeconds: z.number().int().min(0).max(86400, t('validation.configSchema.mustBeAtMost24')),
    pushover: z.object({
      enabled: z.boolean(),
      userKey: z.string(),
      appToken: z.string(),
      sound: z.string(),
    }),
    ntfy: z.object({ enabled: z.boolean(), server: z.string(), topic: z.string(), token: z.string().nullable() }), // null clears the token (spec 020)
    webhook: z.object({ enabled: z.boolean(), url: z.string(), authHeader: z.string(), insecureTls: z.boolean() }),
    mqtt: z.object({ enabled: z.boolean() }),
  })
  .superRefine((data, ctx) => {
    checkTestBoxEvent(data.events, ctx);
    // Pushover keys are exactly 30 letters/digits; "********" is the stored, masked value, and
    // "(from SQMeter)" the one SQMeter shared, filled in by the device at the save (spec 024).
    const pushoverKey = /^([A-Za-z0-9]{30}|\*{8}|\(from SQMeter\))$/;
    if (data.pushover.enabled && !pushoverKey.test(data.pushover.userKey.trim())) {
      ctx.addIssue({
        code: 'custom',
        path: ['pushover', 'userKey'],
        message: t('validation.configSchema.theUserKeyIsThe'),
      });
    }
    if (data.pushover.enabled && !pushoverKey.test(data.pushover.appToken.trim())) {
      ctx.addIssue({
        code: 'custom',
        path: ['pushover', 'appToken'],
        message: t('validation.configSchema.theAppTokenIsThe'),
      });
    }
    if (data.ntfy.enabled) {
      const server = parseHttpUrl(data.ntfy.server);
      if (server.error) ctx.addIssue({ code: 'custom', path: ['ntfy', 'server'], message: server.error });
      if (!data.ntfy.topic) {
        ctx.addIssue({ code: 'custom', path: ['ntfy', 'topic'], message: t('validation.configSchema.topicIsRequired') });
      }
    }
    if (data.webhook.enabled) {
      const url = parseHttpUrl(data.webhook.url);
      if (url.error) ctx.addIssue({ code: 'custom', path: ['webhook', 'url'], message: url.error });
    }
  });

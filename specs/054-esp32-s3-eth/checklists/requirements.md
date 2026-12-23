# Requirements Checklist: The ESP32-S3-ETH on the Carrier v2.0

- [x] Every requirement is testable and has a native test or a bench step
- [x] The classic build's behaviour is unchanged (its heap caps, presets, rules and texts; native tests pass)
- [x] Principles I-III not relaxed; Principle I gains the supply rule
- [x] Constitution amendment (12.5.0) with its Sync Impact Report
- [x] Each build refuses the other's image
- [x] A board for the other chip drives nothing
- [x] ADC2 current sense can't be saved where it can't be read; unreadable reads refuse moves
- [x] Motor outputs never switched on from off without the supply
- [x] Docs updated with the behaviour (IX)
- [x] Owner assumptions recorded (spec.md)
- [ ] Bench checks done on the real board (owner)
- [ ] UI mockup review (owner)

# Dolby DAX tuning

`dax-default.xml` is stock 2.0.208's `vendor/etc/dolby/dax-default.xml` with speaker-only
changes from tester listening tests and a small headphone bass boost. Everything else
(Bluetooth and other outputs) is stock, byte for byte. Gains are in 1/16 dB.

- Profile Music, speaker: Intelligent EQ Warm (`ieq_preset` 3, was Balanced), speaker
  virtualizer on.
- Profile Dynamic (the default), speaker: the same settings as Music's speaker above (IEQ on,
  amount 9, dialogue enhancer off, volmax boost 16, virtualizer on from band 0). Its
  headphone and global settings are unchanged.
- Bass, audio optimizer, added to stock's values. DAX bands are fixed at 47, 141, 234 Hz
  and so on, and the gain between two band centres follows the curve through them (on a
  log frequency axis). The wanted points sit between the first two bands, so the band
  gains are solved for them:
  - all four speaker tunings: 47 Hz +10 (0.6 dB), 141 Hz +36 (2.25 dB), which gives
    +1 dB at 60 Hz and +2 dB at 120 Hz over stock (landscape and spatializer tunings keep
    most of stock's -15 dB cut at 47 Hz, now -14.4 dB);
  - both headphone tunings: 47 Hz +24 (1.5 dB), a small boost that fades out by about
    90 Hz (+0.6 dB) and is gone at 141 Hz. Headphones are otherwise stock.

The Dolby service keeps settings changed in the app. After a dirty flash, Reset in the
Dolby app loads these defaults.

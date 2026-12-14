# Android frontends and edition shortcuts

Public component: `com.prey.staticrecomp/com.prey.staticrecomp.Launch`.
Action: `com.prey.staticrecomp.action.LAUNCH` (an omitted action is also accepted for explicit intents).
The alias has no intent filters, including on Android 15. It targets the translucent, no-Recents
frontend activity in the launcher process. `GameActivity` is private to the app.

The only accepted extra is the **string** `edition`: `prey` (base Prey) or `whiplash` (Mooncrash).
Omit it to use the last edition that presented a frame, defaulting to Prey. Unknown extras,
wrong types, other actions, URIs, MIME types, ClipData and selectors are rejected.
Paths, game arguments, renderer overrides and commands cannot be passed through this entry.

```sh
adb shell am start -n com.prey.staticrecomp/.Launch -a com.prey.staticrecomp.action.LAUNCH --es edition prey
adb shell am start -n com.prey.staticrecomp/.Launch -a com.prey.staticrecomp.action.LAUNCH --es edition whiplash
adb shell am start -n com.prey.staticrecomp/.Launch -a com.prey.staticrecomp.action.LAUNCH
```

Configure files/access, driver and any texture conversion in the normal launcher first.
The frontend reuses all normal readiness/recovery checks with saved options. Ready games start
without displaying launcher controls; missing setup reveals the normal launcher and guidance.
A running game is brought forward, even if a different edition was requested. To switch editions,
use the game's main-menu switch; a frontend never quits or kills a campaign. Repeated requests
coalesce while startup is in progress. A game started here returns behind the caller on clean exit.

Long-press the app icon for **Play Prey** and **Play Mooncrash**, translated into the selected
launcher language, with distinct procedural icons. Shortcuts are refreshed after installation
inspection; absent editions are removed from the dynamic list and pinned copies are disabled.

## ES-DE

In `ES-DE/custom_systems/es_find_rules.xml` add this rule inside `ruleList` (or create that root):

```xml
<emulator name="PREY_PORT">
  <rule type="androidpackage"><entry>com.prey.staticrecomp/com.prey.staticrecomp.Launch</entry></rule>
</emulator>
```

In `ES-DE/custom_systems/es_systems.xml`, add these entries inside `systemList`. Place empty marker
files `Prey.prey` in `ROMs/prey` and `Mooncrash.mooncrash` in `ROMs/mooncrash`; their contents are unused.

```xml
<system>
  <name>prey</name><fullname>Prey</fullname><path>%ROMPATH%/prey</path><extension>.prey</extension>
  <command label="Prey">%EMULATOR_PREY_PORT% %ACTION%=com.prey.staticrecomp.action.LAUNCH %EXTRA_edition%=prey</command>
  <platform>pc</platform><theme>pc</theme>
</system>
<system>
  <name>mooncrash</name><fullname>Prey: Mooncrash</fullname><path>%ROMPATH%/mooncrash</path><extension>.mooncrash</extension>
  <command label="Mooncrash">%EMULATOR_PREY_PORT% %ACTION%=com.prey.staticrecomp.action.LAUNCH %EXTRA_edition%=whiplash</command>
  <platform>pc</platform><theme>pc</theme>
</system>
```

These use ES-DE's documented [Android package rules and intent extras](https://docs.es-de.org/install/#emulator-configuration-for-android).
Do not add `%DATA%`, ROM/path extras or task-clearing flags.

## Daijishō (and other intent-based frontends)

Create two custom players with these **Player am start arguments** respectively:

```text
-n com.prey.staticrecomp/.Launch -a com.prey.staticrecomp.action.LAUNCH --es edition prey
-n com.prey.staticrecomp/.Launch -a com.prey.staticrecomp.action.LAUNCH --es edition whiplash
```

Disable **Kill package processes before am start** and omit clear-task/clear-top, data and ROM arguments.
The field syntax follows the [Daijishō start-arguments guide](https://github.com/TapiocaFox/Daijishou/wiki/Start-Arguments-Cheat-Sheet).
For Beacon/Recompa or another configurable launcher, use the same component, action and string extra;
frontend-specific configuration screens and return behavior still require device verification.

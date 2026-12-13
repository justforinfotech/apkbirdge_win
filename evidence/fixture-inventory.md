# P0 fixture inventory

Inspect with `fixtures/inspect.sh` (APK Analyzer from Android Command-line Tools 19.0). The APK build uses Android Platform 35 revision 2, Build Tools 35.0.0, JDK 17 and a local throwaway signing key. The key is not part of the source tree. `out/fixtures/sha256.txt` is specific to each signing build; the runner is built against that build's generated list of hashes and packaged launcher descriptors.

Each signed APK contains exactly one `classes.dex`. The packaged launcher is `org.apkbridge.fixture.CounterActivity`. No requested permissions. APK signatures and ZIP alignment were verified. This is a static inspection; no physical Android device was available for a reference run.

| Fixture | `Step.next` emitted operations | Expected label on launch and after two clicks |
| --- | --- | --- |
| A | `add-int/lit8` with `0x1`; `return` | 0, 1, 2 |
| B | `add-int/lit8` with `0x2`; `return` | 0, 2, 4 |
| Negative control | `add-int/lit8` with `0x1`; `invoke-static Math.abs(I)I`; `move-result`; `return` | 0; first click stops at the unsupported API |

The analyzer disassembly of A and B differed on exactly the `add-int/lit8` literal. Activity fields are `count:I` and `label:Landroid/widget/TextView;`. `onCreate` creates a layout, label, and button; attaches the listener; and mounts the layout. `onClick` loads the field, calls the local DEX `Step.next(I)I`, stores the field, converts to a string, and updates the label. The runner must not choose the step from the file's name or hash.

Emitted opcode inventory: `move-result`, `move-result-object`, `return-void`, `return`, `const/4`, `const-string`, `new-instance`, `iget`, `iget-object`, `iput`, `iput-object`, `invoke-virtual`, `invoke-super`, `invoke-direct`, `invoke-static`, `add-int/lit8`. The unused `Step` constructor also contains `invoke-direct Object.<init>()`.

External call surface: `Activity.<init>()`, `Activity.onCreate(Bundle)`, the context constructors for `LinearLayout`, `TextView`, and `Button`, `LinearLayout.setOrientation(int)`, `LinearLayout.addView(View)`, `TextView.setText(CharSequence)`, `Button.setText(CharSequence)`, `Button.setOnClickListener(View.OnClickListener)`, `CounterActivity.setContentView(View)` (inherited), and `Integer.toString(int)`. The negative control adds `Math.abs(int)`, deliberately out of scope.

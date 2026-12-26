# Example build coverage

The example workflows select supported combinations before starting build
runners, then compile up to five examples for the same board in each job.
Each batch sets up its toolchain once, reports every example result, and fails
if any example fails. Later examples in the batch still run after a failure.

## Default coverage

Coverage is defined in [example_coverage.json](examples/example_coverage.json).
The representative board is `tlora_pager`. If an example's `ci.json` excludes
that board, the first supported board in [boards.json](examples/boards.json)
is selected instead.

| Workflow | Coverage |
| --- | --- |
| [FactoryExamples](workflows/factory_examples_ci.yml) | Factory example on all supported boards |
| [LvglExamples](workflows/lvgl_examples_ci.yml) | All LVGL examples on one representative board |
| [BaseExamples](workflows/base_examples_ci.yml) | Hello world, board and peripheral examples on all supported boards; the listed GPS parsing, time formatting/synchronization, SD benchmark and sensor stream examples use one representative board |
| [RadioExamples](workflows/radio_examples_ci.yml) | One transmit example per radio family on all supported boards; remaining examples on one representative board |

Pull requests and pushes to `master` use path filters. Factory changes run
`FactoryExamples`, and LVGL, radio, and base example changes select their
corresponding workflows. Changes to shared library code, board metadata,
manifests, CI matrices, scripts, or the reusable workflow run each affected
build workflow.

The broader base coverage retains the GPS initialization, RTC alarm, SD test,
sensor Euler, audio, power, and sleep examples across their supported boards.
The radio transmit checks retain each board's driver and pin configuration for
LR1121, SI4432, SX1262, and SX1280. Existing per-example `ci.json` target gates
and `active_radio` settings apply in every mode.

## Full regression

Open **Actions**, select the example workflow, click **Run workflow**, and
enable **full_matrix** to compile every supported board/example combination.
Use this when changing board support, the display helper, peripheral adapters,
or build options. The run summary shows the selected compilation and job counts;
each build job reports its individual example results.

## Maintaining coverage

- Add CI boards to [boards.json](examples/boards.json). Factory and the board
  and driver checks expand with this list; representative examples stay bounded.
- Add sketches to their category's example list. Missing files and malformed
  `ci.json` files fail matrix preparation instead of wasting build runners.
- Base examples default to all supported boards. Add a representative override
  only when another retained board check covers the corresponding hardware path.
- For a new radio family, add an initialization/transmit check to
  `all_board_examples` so every supported board still compiles that driver.
- Review layouts, input behavior, and rendering on supported displays separately
  from compilation.

ESP32 core and index caches are shared across categories and keyed by the pinned
core version. ThirdParty libraries are resolved to one commit per workflow run,
cached at their actual download path, and passed to Arduino CLI with
`--libraries`. Every batch uses the same dependency revision. Superseded runs
of the same category, branch, and coverage mode are cancelled.

The Pages deployment and stale-issue workflows have separate triggers and do
not create example build matrices.

# Semantic test coverage

This is the semantic-analysis test contract for the language currently parsed by
the frontend. Function declarations and C-style control-flow statements are
not part of the current AST, so their planned rules remain deferred.

The suite is run with:

```sh
tests/run_semantic_tests.sh -b build/vyoma
```

## Covered rules

| Rule area | Passing coverage | Failing coverage |
|---|---|---|
| Names and declarations | `pass/01_basic_types.vy` | `fail/01_undeclared_identifier.vy`, `fail/02_redeclaration.vy` |
| Numeric and assignment types | `pass/01_basic_types.vy` | `fail/09_type_mismatch.vy` |
| Boolean and comparison expressions | `pass/07_arrays_and_operators.vy` | `fail/10_boolean_arithmetic.vy` |
| Quantities and temporal arithmetic | `pass/02_units_and_time.vy`, `pass/07_arrays_and_operators.vy` | `fail/03_epoch_plus_epoch.vy`, `fail/11_quantity_mismatch.vy` |
| Time-grid validation | `pass/05_sweep_when.vy` | `fail/08_invalid_timegrid.vy` |
| Arrays and indexing | `pass/06_collections.vy`, `pass/07_arrays_and_operators.vy` | `fail/12_bad_index.vy`, `fail/13_array_type_mismatch.vy` |
| Domain constructors and initializers | `pass/03_domain_constructors.vy` | `fail/04_missing_domain_field.vy` |
| Spatial-vector frames and operations | `pass/04_spatial_vectors.vy`, `pass/08_domain_methods.vy`, `pass/09_remaining_domain_rules.vy` | `fail/05_frame_mismatch.vy` |
| Domain methods and constructors | `pass/08_domain_methods.vy`, `pass/09_remaining_domain_rules.vy` | covered by frame and type failures |
| Read-only domain attributes | `pass/03_domain_constructors.vy` | `fail/14_readonly_attribute.vy`, `fail/15_readonly_collection.vy` |
| Domain constant constraints and epoch validation | `pass/09_remaining_domain_rules.vy` | `fail/18_invalid_constant_domain_values.vy`, `fail/19_invalid_epoch.vy` |
| Printable values | `pass/05_sweep_when.vy` | `fail/20_invalid_print.vy` |
| Void declarations and constant diagnostics | — | `fail/21_void_variable.vy`, `fail/22_constant_division_by_zero.vy` |
| Calendar and time-grid boundaries | `pass/10_leap_day.vy` | `fail/23_invalid_calendar_dates.vy`, `fail/26_timegrid_boundaries.vy` |
| Matrix element-type validation | — | `fail/25_matrix_element_type.vy` |
| Duplicate-diagnostic regression | — | `fail/24_print_single_diagnostic.vy` |
| `sweep` and `when` | `pass/05_sweep_when.vy` | `fail/06_when_outside_sweep.vy`, `fail/16_sweep_axis_write.vy`, `fail/17_sweep_outer_write.vy` |
| Assignment target validation | — | `fail/07_invalid_assignment.vy` |

## Annotation coverage

The semantic analyzer annotates the AST with constant values, purity, read-only
paths, and sweep dependency masks. These annotations are consumed by later AST
optimization and code-generation stages. The current command-line interface
does not print those annotations independently, so annotation behavior is
validated through the typed semantic checks and will receive differential
`--dump-typed-ast` tests when the optimizer interface is added.

## Deferred rules

The following planned rules are intentionally not represented by fixtures yet:

- function declaration collection and function calls;
- return-path analysis;
- `break`/`continue` placement;
- function purity and global-write analysis;
- matrix dimension checking for non-literal/runtime-shaped matrices;
- orbit variant tracking when an `Orbit` value is not tied to a visible constructor;
- normalized unit conversion and compile-time Epoch-to-J2000 folding;
- independent typed-AST differential tests.

These require additional shape/variant metadata or a typed-AST comparison
harness that is not present in the current frontend scope.

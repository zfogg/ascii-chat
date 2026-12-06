#include "../../catch2_c_assertions.h"
/* The external trace fixture also uses these cases to produce protobuf bytes.
 */
#define CHECK(value) REQUIRE(value)
#define main otel_contract_fixture_main
#include "../../standalone/media/otel_contract_test.c"
#undef main
#undef CHECK

void otel_adapter_test_setup(void) {
  log_init(NULL, LOG_ERROR, false, false);
}
void adapter_test_bounded_sampling(void) {
  bounded_sampling();
}
void adapter_test_dropped_errors(void) {
  dropped_errors();
}
void adapter_test_retained_budget(void) {
  retained_budget();
}
void adapter_test_sqlite_prepare(void) {
  sqlite_prepare_contract();
}
void adapter_test_query_catalog(void) {
  catalog_contract();
}

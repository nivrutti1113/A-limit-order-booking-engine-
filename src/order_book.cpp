#include "lob/order_book.hpp"

namespace lob {

// Explicit template instantiations to ensure everything compiles cleanly into liblob
template class GenericOrderBook<LevelBackendType::Map>;
template class GenericOrderBook<LevelBackendType::Flat>;

} // namespace lob

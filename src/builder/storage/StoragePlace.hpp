#pragma once

/// @file StoragePlace.hpp
/// Address-preserving projections (index, field, casts, StateGet) over an
/// assignable AWST place.

#include "awst/Node.h"

#include <memory>
#include <stdexcept>

namespace puyasol::builder
{

struct StoragePlace
{
	/// Only these wrappers preserve the addressed storage location. Callers
	/// stop at StateGet when they need an unmaterialized raw projection.
	static std::shared_ptr<awst::Expression> projectionBase(
		std::shared_ptr<awst::Expression> const& value)
	{
		if (auto index = std::dynamic_pointer_cast<awst::IndexExpression>(value)) return index->base;
		if (auto field = std::dynamic_pointer_cast<awst::FieldExpression>(value)) return field->base;
		if (auto cast = std::dynamic_pointer_cast<awst::ReinterpretCast>(value)) return cast->expr;
		if (auto decode = std::dynamic_pointer_cast<awst::ARC4Decode>(value)) return decode->value;
		if (auto read = std::dynamic_pointer_cast<awst::StateGet>(value)) return read->field;
		return nullptr;
	}

	/// Rebuild a projection with a resolved base, preserving all node metadata.
	static std::shared_ptr<awst::Expression> withProjectionBase(
		std::shared_ptr<awst::Expression> const& value,
		std::shared_ptr<awst::Expression> base)
	{
		if (auto const* node = dynamic_cast<awst::IndexExpression const*>(value.get()))
		{
			auto copy = std::make_shared<awst::IndexExpression>(*node);
			copy->base = std::move(base); return copy;
		}
		if (auto const* node = dynamic_cast<awst::FieldExpression const*>(value.get()))
		{
			auto copy = std::make_shared<awst::FieldExpression>(*node);
			copy->base = std::move(base); return copy;
		}
		if (auto const* node = dynamic_cast<awst::ReinterpretCast const*>(value.get()))
		{
			auto copy = std::make_shared<awst::ReinterpretCast>(*node);
			copy->expr = std::move(base); return copy;
		}
		if (auto const* node = dynamic_cast<awst::ARC4Decode const*>(value.get()))
		{
			auto copy = std::make_shared<awst::ARC4Decode>(*node);
			copy->value = std::move(base); return copy;
		}
		if (auto const* node = dynamic_cast<awst::StateGet const*>(value.get()))
		{
			auto copy = std::make_shared<awst::StateGet>(*node);
			copy->field = std::move(base); return copy;
		}
		throw std::logic_error("Expected an address-preserving projection");
	}
};

} // namespace puyasol::builder

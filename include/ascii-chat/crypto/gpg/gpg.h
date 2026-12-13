#pragma once

/**
 * @file
 * @ingroup crypto
 */

/**
 * @brief GPG operations - main header
 * @addtogroup crypto
 * @{
 *
 * This header provides the complete GPG interface by including all submodule
 * headers. Users can include this single header to access all GPG
 * functionality.
 *
 * Submodules:
 * - agent.h: GPG agent connection and communication
 * - export.h: Local OpenPGP public key and agent keygrip lookup
 * - signing.h: Message signing operations
 * - verification.h: Signature verification operations
 */

#include "agent.h"
#include "export.h"
#include "signing.h"
#include "verification.h"

/** @} */

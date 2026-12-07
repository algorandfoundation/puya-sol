if(NOT DEFINED PUYA_SOL OR NOT DEFINED SOURCE_DIR OR NOT DEFINED OUTPUT_ROOT)
    message(FATAL_ERROR "PUYA_SOL, SOURCE_DIR, and OUTPUT_ROOT are required")
endif()

get_filename_component(output_leaf "${OUTPUT_ROOT}" NAME)
if(NOT output_leaf STREQUAL "divergence-policy-test-output")
    message(FATAL_ERROR
        "refusing to clean unexpected divergence test output: ${OUTPUT_ROOT}")
endif()

file(REMOVE_RECURSE "${OUTPUT_ROOT}")
file(MAKE_DIRECTORY "${OUTPUT_ROOT}")

function(run_frontend case_name source_name expected_result expected_text)
    set(case_output "${OUTPUT_ROOT}/${case_name}")
    execute_process(
        COMMAND "${PUYA_SOL}"
            --source "${SOURCE_DIR}/${source_name}"
            --output-dir "${case_output}"
            --no-puya
            ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
    )
    set(output "${stdout}\n${stderr}")

    if(NOT "${result}" STREQUAL "${expected_result}")
        message(FATAL_ERROR
            "${case_name} returned '${result}', expected "
            "'${expected_result}':\n${output}")
    endif()
    if(NOT expected_text STREQUAL "")
        string(FIND "${output}" "${expected_text}" match_index)
        if(match_index EQUAL -1)
            message(FATAL_ERROR
                "${case_name} output did not contain "
                "'${expected_text}':\n${output}")
        endif()
    endif()

    if(expected_result EQUAL 0)
        if(NOT EXISTS "${case_output}/awst.json")
            message(FATAL_ERROR "${case_name} did not emit awst.json")
        endif()
    elseif(EXISTS "${case_output}/awst.json")
        message(FATAL_ERROR
            "${case_name} emitted AWST despite a denied divergence")
    endif()
    set(frontend_output "${output}" PARENT_SCOPE)
    set(frontend_awst_path "${case_output}/awst.json" PARENT_SCOPE)
endfunction()

# Errors remain visible at --log-level error, so log filtering cannot turn an
# unapproved adaptation into an apparently successful compile.
run_frontend(
    basefee_denied BlockBaseFee.sol 1
    "--allow-divergence block-basefee"
    --log-level error)
run_frontend(
    basefee_allowed BlockBaseFee.sol 0 ""
    --allow-divergence block-basefee)

run_frontend(seed_denied BlockSeed.sol 1 "--allow-divergence block-prevrandao")
# Acknowledged: compiled, and the divergence is recorded in the compilation log only.
run_frontend(seed_allowed BlockSeed.sol 0 ""
    --allow-divergence block-prevrandao --allow-divergence block-difficulty)
file(READ "${OUTPUT_ROOT}/seed_allowed/puya-sol.log" seed_log)
string(FIND "${seed_log}" "not secure randomness" seed_noted)
string(FIND "${frontend_output}" "not secure randomness" seed_printed)
if(seed_noted EQUAL -1 OR NOT seed_printed EQUAL -1)
    message(FATAL_ERROR "an acknowledged block seed must be noted in the log and not printed:\n${frontend_output}")
endif()
file(READ "${frontend_awst_path}" seed_awst)
string(FIND "${seed_awst}" "FirstValid" first_valid_read)
string(FIND "${seed_awst}" "\"Round\"" execution_round_read)
if(first_valid_read EQUAL -1 OR NOT execution_round_read EQUAL -1)
    message(FATAL_ERROR "block seed must use transaction FirstValid, not execution Round")
endif()
# The read has no guard: a transaction without an earlier round fails, it does not get a seed of zero.
string(FIND "${seed_awst}" "ConditionalExpression" seed_guarded)
if(NOT seed_guarded EQUAL -1)
    message(FATAL_ERROR "block seed must be read unconditionally")
endif()

run_frontend(
    address_balance_denied AddressBalance.sol 1
    "--allow-divergence address-balance-units")
run_frontend(
    address_balance_allowed AddressBalance.sol 0 ""
    --allow-divergence address-balance-units)
# Yul balance()/selfbalance() are the same adaptation as address.balance.
run_frontend(
    assembly_balance_denied AssemblyBalance.sol 1
    "--allow-divergence address-balance-units")
run_frontend(
    assembly_balance_allowed AssemblyBalance.sol 0 ""
    --allow-divergence address-balance-units)

# block.coinbase and Yul coinbase() are one adaptation: the zero address, or the address of --evm-coinbase.
run_frontend(coinbase_denied BlockCoinbase.sol 1 "--allow-divergence block-coinbase")
run_frontend(coinbase_allowed BlockCoinbase.sol 0 "" --allow-divergence block-coinbase)
run_frontend(assembly_coinbase_denied AssemblyCoinbase.sol 1 "--allow-divergence block-coinbase")
run_frontend(assembly_coinbase_allowed AssemblyCoinbase.sol 0 "" --allow-divergence block-coinbase)
run_frontend(coinbase_configured BlockCoinbase.sol 0 "--evm-coinbase address"
    --evm-coinbase 0x1111111111111111111111111111111111111111)
run_frontend(assembly_coinbase_configured AssemblyCoinbase.sol 0 "--evm-coinbase address"
    --evm-coinbase 0x1111111111111111111111111111111111111111)

# The EVM profile always has an account template (by default xchain-accounts' AlgoXEvmLsig): a payment to a
# 160-bit identity reaches its xchain account, so it needs no divergence, and none exists to pay a keyless one.
run_frontend(
    native_value_evm NativeValueTransfer.sol 0 ""
    --contract-abi evm)
run_frontend(
    native_value_divergence_removed NativeValueTransfer.sol 2
    "does not recognize 'native-value-transfer'"
    --contract-abi evm --allow-divergence native-value-transfer)

# Every source-level payment route uses the same receiver/policy boundary,
# including assembly words and selfdestruct's CloseRemainderTo beneficiary.
set(payment_template "0ceeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee")
foreach(payment_source NativeValueTransfer NativeValueSelfdestruct NativeValueAssembly)
    # A Yul `call` to a runtime address is also the low-level call adaptation.
    if(payment_source STREQUAL "NativeValueAssembly")
        set(call_outcome --allow-divergence low-level-call-outcome --allow-divergence gasleft)
    else()
        set(call_outcome "")
    endif()
    run_frontend(
        ${payment_source}_evm ${payment_source}.sol 0 ""
        --contract-abi evm ${call_outcome})
    run_frontend(
        ${payment_source}_native ${payment_source}.sol 0 "" ${call_outcome})
    run_frontend(
        ${payment_source}_xchain ${payment_source}.sol 0 ""
        --contract-abi evm --xchain-template "${payment_template}" ${call_outcome})
    file(READ "${frontend_awst_path}" payment_awst)
    # selfdestruct pays a convention address's derived account directly (an
    # application ID with no application is paid too, as solc pays an address
    # without code); the other payments branch on the application's existence.
    if(payment_source STREQUAL "NativeValueSelfdestruct")
        set(receiver_texts "sha512_256")
    else()
        set(receiver_texts "sha512_256" "AppAddress")
    endif()
    foreach(required_text ${receiver_texts})
        string(FIND "${payment_awst}" "${required_text}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${payment_source} omitted receiver handling: ${required_text}")
        endif()
    endforeach()
    if(payment_source STREQUAL "NativeValueSelfdestruct")
        string(FIND "${payment_awst}" "CloseRemainderTo" found)
    else()
        string(FIND "${payment_awst}" "transfer amount exceeds uint64" found)
    endif()
    if(found EQUAL -1)
        message(FATAL_ERROR "${payment_source} omitted close/amount handling")
    endif()
endforeach()

# No payment is emitted for a constant-zero Yul call. Solc-typed application
# calls and new-app funding have a proven native escrow, not a lossy account.
run_frontend(
    native_zero_assembly_denied NativeValueZeroAssembly.sol 1
    "--allow-divergence low-level-call-outcome" --contract-abi evm)
# A call's gas operand is never read: `gas()` there needs no gasleft acknowledgment.
run_frontend(
    native_zero_assembly_gas_unread NativeValueZeroAssembly.sol 0 ""
    --contract-abi evm --allow-divergence low-level-call-outcome)
string(FIND "${frontend_output}" "gasleft" gas_unread_index)
if(NOT gas_unread_index EQUAL -1)
    message(FATAL_ERROR "a call's gas() operand asked for gasleft:\n${frontend_output}")
endif()
run_frontend(
    native_zero_assembly NativeValueZeroAssembly.sol 0 ""
    --contract-abi evm --allow-divergence low-level-call-outcome --allow-divergence gasleft)
run_frontend(native_known_app NativeValueKnownApp.sol 0 "" --contract-abi evm)

# Missing static-call write protection only warns. The independent low-level
# call outcome divergence still requires acknowledgment.
run_frontend(
    staticcall_outcome_denied StaticCall.sol 1
    "--allow-divergence low-level-call-outcome")
run_frontend(
    staticcall_partially_allowed StaticCall.sol 1
    "--allow-divergence low-level-call-outcome"
    --allow-divergence staticcall)
run_frontend(
    staticcall_warns StaticCall.sol 0
    "[allowed AVM adaptation: staticcall] AVM does not enforce the EVM read-only guarantee"
    --allow-divergence low-level-call-outcome)
# Acknowledged, it goes to the compilation log only.
run_frontend(
    staticcall_acknowledged StaticCall.sol 0 ""
    --allow-divergence staticcall
    --allow-divergence low-level-call-outcome)
string(FIND "${frontend_output}" "[allowed AVM adaptation: staticcall]" acknowledged_index)
file(READ "${OUTPUT_ROOT}/staticcall_acknowledged/puya-sol.log" acknowledged_log)
string(FIND "${acknowledged_log}" "note: [allowed AVM adaptation: staticcall]" logged_index)
if(NOT acknowledged_index EQUAL -1 OR logged_index EQUAL -1)
    message(FATAL_ERROR "an acknowledged staticcall is printed, or missing from the log:\n${frontend_output}")
endif()
run_frontend(
    staticcall_warning_filtered StaticCall.sol 0 ""
    --allow-divergence low-level-call-outcome --log-level error)

run_frontend(
    typed_staticcall_warns TypedStaticCall.sol 0
    "[allowed AVM adaptation: staticcall] AVM does not enforce the EVM read-only guarantee")
string(REGEX MATCHALL "\\[allowed AVM adaptation: staticcall\\]" static_warnings "${frontend_output}")
list(LENGTH static_warnings static_warning_count)
if(NOT static_warning_count EQUAL 4)
    message(FATAL_ERROR
        "expected warnings for view/pure/getter/pointer calls only, got ${static_warning_count}:\n${frontend_output}")
endif()
# Yul call/staticcall follow Solidity's .call/.staticcall: an application
# target's outcome needs the opt-in; a precompile's result is local.
run_frontend(
    assembly_staticcall_needs_outcome_optin AssemblyStaticCall.sol 1
    "--allow-divergence low-level-call-outcome")
run_frontend(
    assembly_staticcall_warns AssemblyStaticCall.sol 0
    "[allowed AVM adaptation: staticcall] AVM does not enforce the EVM read-only guarantee"
    --allow-divergence low-level-call-outcome)
run_frontend(
    assembly_precompile_call_allowed AssemblyPrecompileCall.sol 0 "")

run_frontend(
    delegatecall_denied DelegateCall.sol 1
    "--allow-divergence delegatecall")
run_frontend(
    delegatecall_allowed DelegateCall.sol 0 ""
    --allow-divergence delegatecall)
# --delegate-calls runs it, but a failing delegated copy aborts the call
# instead of returning false: the outcome diverges like any low-level call's.
run_frontend(
    delegate_calls_delegatecall_denied DelegateCall.sol 1
    "--allow-divergence low-level-call-outcome" --delegate-calls)
run_frontend(
    delegate_calls_delegatecall_allowed DelegateCall.sol 0 ""
    --delegate-calls --allow-divergence low-level-call-outcome)
# --delegatable makes a delegatecall target, which makes no delegatecall itself.
run_frontend(
    delegatable_only_delegatecall_denied DelegateCall.sol 1
    "--delegate-calls emulates it" --delegatable)

# A contract that calls itself is built only on request.
run_frontend(
    self_call_not_requested SelfCall.sol 1
    "calls itself here, which an AVM application cannot do. With --self-calls"
    --allow-divergence low-level-call-outcome)
# A low-level self-call is a real CALL through a delegate copy; its outcome
# diverges like any low-level call's.
run_frontend(
    self_call_denied SelfCall.sol 1
    "--allow-divergence low-level-call-outcome" --self-calls)
run_frontend(
    self_call_allowed SelfCall.sol 0 ""
    --self-calls --allow-divergence low-level-call-outcome)

run_frontend(
    try_catch_denied TryCatch.sol 1
    "--allow-divergence try-catch")
run_frontend(
    try_catch_allowed TryCatch.sol 0 ""
    --allow-divergence try-catch
    --allow-divergence low-level-call-outcome)

# abi.decode of an address is exact in both profiles (either address width): no
# opt-in, and the retired `abi-address` divergence name is rejected.
run_frontend(abi_address AbiDecodeAddress.sol 0 "")
run_frontend(
    abi_address_evm AbiDecodeAddress.sol 0 ""
    --contract-abi evm)
run_frontend(abi_address_nested AbiDecodeNestedAddress.sol 0 "")
run_frontend(
    abi_address_retired AbiDecodeAddress.sol 2
    "--allow-divergence does not recognize 'abi-address'"
    --allow-divergence abi-address)
run_frontend(abi_address_none AbiDecodeNoAddress.sol 0 "")

run_frontend(
    unknown_opt_in Minimal.sol 2
    "--allow-divergence does not recognize 'all'"
    --allow-divergence all)

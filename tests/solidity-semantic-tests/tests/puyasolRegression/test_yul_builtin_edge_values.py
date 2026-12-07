"""Yul arithmetic, comparison, bitwise, shift, byte, signextend, exp, addmod and mulmod over cross products of edge
values (0, 1, 2^64, 2^255 - 1, 2^255, 2^256 - 1 and neighbours), with variable, constant, zero and folded operands.
Each call chains a keccak256 over every result of one builtin or expression. Expectations: solc 0.8.38 on an EVM."""
import pytest

from framework.dual import compile_app
from framework.evm import evm_call, words

BYTES32 = ("bytes32",)

YUL_EDGE_VALUES_ARITHMETIC = (  # signature, arguments, result types, results
    ("h_add()", (), BYTES32, (words(0xf6a11b267f3ac16cc41a58bbb0031ac2f1edfd9905ab2b453c16f0b63cc1c639),)),
    ("h_sub()", (), BYTES32, (words(0x851a20de8af210facabf0321729fc3dffc82e7386217ae526358157e3ee0b0c5),)),
    ("h_mul()", (), BYTES32, (words(0x512353dfdbd7838a43b0b57c88e1ebb3b78303405493b1eb0645715e7611085c),)),
    ("h_div()", (), BYTES32, (words(0xf4b2001e12661fa22cb068099a482fcecc86d4c06a1c40a1214ecc46daf3c338),)),
    ("h_sdiv()", (), BYTES32, (words(0x15496ab4b323a5561a65e88d700d2be4a605efae8aefe0018b268faa335ce476),)),
    ("h_mod()", (), BYTES32, (words(0x9b49e5901fc905c305bebd360a1dff44f215f472c239e543eeefd5ba4aa9eab2),)),
    ("h_smod()", (), BYTES32, (words(0x2844f94185fd15157811965fd2cbb3b1bb9c3a6ab09f0c0a7273c9cc39760b73),)),
    ("h_not()", (), BYTES32, (words(0x2ce337a13ce0025f31a4f42138af16dc43c70dd671a7cc0d5fb957e1c256067f),)),
    ("h_iszero()", (), BYTES32, (words(0xdeb02c53b233bdc62b7195b341c29cda1d9e8607b05e4220be404349b62c2926),)),
)

YUL_EDGE_VALUES_COMPARISON_BITWISE_SHIFT = (  # signature, arguments, result types, results
    ("h_lt()", (), BYTES32, (words(0x4cb06c83b47729d86da9c73b197d12418dbf6c13e615a89de8361df0aab22bf4),)),
    ("h_gt()", (), BYTES32, (words(0x5fab2c03179085e4cf53470b087bad06024d394c8c411b0078d5a98bce767a2c),)),
    ("h_slt()", (), BYTES32, (words(0x28c56d319cf1b0c572065fcb5aabec779c60bd1a9415a707a0b1c670a30bcf5e),)),
    ("h_sgt()", (), BYTES32, (words(0xaab46ce621f8b49edb357bf51ac6044df6d202f2966eeb17762e479db8432fb),)),
    ("h_eq()", (), BYTES32, (words(0x70b7cd33dc94291a9e9ed4318db10f03a29cccd4852697a6ef367e8ea268da2c),)),
    ("h_and()", (), BYTES32, (words(0x8fd139e1041eafee5bfad3fbc37053ec8c3fe8cfcf3a5fdfb18a0818dfdc9d00),)),
    ("h_or()", (), BYTES32, (words(0xbf5c45287b3284e402f7c0de2814462fb3306699f3b8f9dc0d99fec8fa6555fc),)),
    ("h_xor()", (), BYTES32, (words(0x2b601239404ed5d1eac12f9ef8e156936c8ce330526afdca18e9c613416e3d0e),)),
    ("h_shl()", (), BYTES32, (words(0x5ca26d2008fa80e982d58ae4d78c67e688f3a72fe50db2c42ddc3e2b8f1c30c8),)),
    ("h_shr()", (), BYTES32, (words(0x68d8d28d6d675843b083c92ad20e918d7996cd012acd60be930be469fed7ef3e),)),
    ("h_sar()", (), BYTES32, (words(0x46d6bf3363334649a270ea62f90885d456f1382ec99010282d106851fbcf5cd4),)),
)

YUL_EDGE_VALUES_BYTE_EXP_MODULAR = (  # signature, arguments, result types, results
    ("h_byte()", (), BYTES32, (words(0x16e2c89264332951d2e93b686402803d07a39329fb42e1df79b8345e528cfce),)),
    ("h_signextend()", (), BYTES32, (words(0x8f872d52033efc2faa410583bdf20a4708cb597bfd702ce9c194ba7c33f96758),)),
    ("h_exp()", (), BYTES32, (words(0x7d06011de7d19aa5823da1c88fc7b7fc97dd2977d8981ebbe4ffcc842f1b7dd6),)),
    ("h_addmod()", (), BYTES32, (words(0xdc02cfc62cd00b8bf0d5b27a3d323f986ca996bef66f892ba2a3511732a1f14f),)),
    ("h_mulmod()", (), BYTES32, (words(0x195540317b93060216f83f14d84f1591e185626712a6c2e5ce8c0bf343d05d01),)),
)

YUL_EDGE_VALUES_CONSTANT_OPERAND_1 = (  # signature, arguments, result types, results
    ("h0()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h1()", (), BYTES32, (words(0xda244172d06707d282068758a63b1d1fb9deb238983a5bb209a8b84327aa70b4),)),
    ("h2()", (), BYTES32, (words(0x4e16326b3800a164d5ebaec642e2866f81c6cb0dfad76d6c5624eb14a0fe3664),)),
    ("h3()", (), BYTES32, (words(0x5944de5af853db988615f9c54a63e7a134a6fedb868bc28d16824625af38c548),)),
    ("h4()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h5()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h6()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h7()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h8()", (), BYTES32, (words(0x8d5f4bb995fd76108d7994c03678da673914de6f163b70fe01e28f1c0f4dd66d),)),
    ("h9()", (), BYTES32, (words(0x4a10d7aa57bdb748d60468b0267ed923dfe9d04112851f75da36c726d27f20e7),)),
    ("h10()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h11()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h12()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
)

YUL_EDGE_VALUES_CONSTANT_OPERAND_2 = (  # signature, arguments, result types, results
    ("h0()", (), BYTES32, (words(0xfe136c09cd71abde56d3370a447dd541cf653b86accbab34929a4bdee38a9ea9),)),
    ("h1()", (), BYTES32, (words(0x6d2ec0235847ec89a9a4b2b2aeb5f42cf5619df2184d282e103ea41cb5ad63f3),)),
    ("h2()", (), BYTES32, (words(0x6d2ec0235847ec89a9a4b2b2aeb5f42cf5619df2184d282e103ea41cb5ad63f3),)),
    ("h3()", (), BYTES32, (words(0x6d2ec0235847ec89a9a4b2b2aeb5f42cf5619df2184d282e103ea41cb5ad63f3),)),
    ("h4()", (), BYTES32, (words(0x816f485b858c1c8bbb22c88a942cff592a1e3dd2059d9c381282e3dfbb8d2ef6),)),
    ("h5()", (), BYTES32, (words(0xb6c319748917cfac1c18a9bb58f13c206ad9204b305aa72c9e1a3462636e3d3),)),
    ("h6()", (), BYTES32, (words(0x49bfe1b90386cf4a4bd233498c5ac9a62fc8b1b9fb63534d7f6852e059db4525),)),
    ("h7()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h8()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h9()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h10()", (), BYTES32, (words(0x9eb1b0439a4c92a0a1726cb818680fc2b9a1c419aa02ed87e154887e6bacb141),)),
    ("h11()", (), BYTES32, (words(0xb9d47b1b7fcf75fe7dd9f4b2d5c34ab935df19b488bf6236dbf5ae3e599dd60c),)),
    ("h12()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
)

YUL_EDGE_VALUES_CONSTANT_OPERAND_3 = (  # signature, arguments, result types, results
    ("h0()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h1()", (), BYTES32, (words(0x9a52758766db37acfc4f22d5eaffbbd7872a39123406b7ce493736b047ab50fb),)),
    ("h2()", (), BYTES32, (words(0x101113cdcb0e2a9bfeab66c5588c5753bb83fb8dacc8a045ad37eda69665e51d),)),
    ("h3()", (), BYTES32, (words(0x197041596a9b388d57fdf2e496520e6daacc6d3da44ad44d3da99f7cecd1960e),)),
    ("h4()", (), BYTES32, (words(0xdd1e3009c68a12a29da47a882593e4b34d34ca189a14965524ab488754a5cc26),)),
    ("h5()", (), BYTES32, (words(0xf22d1563f35e264a83cc36fecc98dbdca0167b66f75addaafacb95ff9585d493),)),
    ("h6()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h7()", (), BYTES32, (words(0x3d2e53b214902ea8b3a99341e7a9a619754b90c6d17f634d1a21cc3b63d8a6f1),)),
    ("h8()", (), BYTES32, (words(0x9c9ed27f5a514b65999c25a6d0e9c73ff4b3c018f111fdb184e64afdb133a3b0),)),
    ("h9()", (), BYTES32, (words(0xf22d1563f35e264a83cc36fecc98dbdca0167b66f75addaafacb95ff9585d493),)),
    ("h10()", (), BYTES32, (words(0xbf822ce52dc3d11472adb4d62c363c41a61d12731108bc40e4113f3499ffcb5d),)),
)

YUL_EDGE_VALUES_ZERO_DIVISOR_FOLDED_1 = (  # signature, arguments, result types, results
    ("h0()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h1()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h2()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h3()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h4()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h5()", (), BYTES32, (words(0x118287207864034beaf578eef7a57942453151086a0aa72366301c13cbe9ebbf),)),
    ("h6()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h7()", (), BYTES32, (words(0x118287207864034beaf578eef7a57942453151086a0aa72366301c13cbe9ebbf),)),
    ("h8()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h9()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h10()", (), BYTES32, (words(0x2acab47e5e2a4b56ca7b70c892bda889d64d4b1a8ce5597e1f64ba75aa0b6a1a),)),
    ("h11()", (), BYTES32, (words(0xed033d5cc6e471f1ca873fc61ba570080bed048583c519c6664bfc5df58f6d59),)),
    ("h12()", (), BYTES32, (words(0x118287207864034beaf578eef7a57942453151086a0aa72366301c13cbe9ebbf),)),
    ("h13()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h14()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h15()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
)

YUL_EDGE_VALUES_ZERO_DIVISOR_FOLDED_2 = (  # signature, arguments, result types, results
    ("h0()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h1()", (), BYTES32, (words(0x6d2ec0235847ec89a9a4b2b2aeb5f42cf5619df2184d282e103ea41cb5ad63f3),)),
    ("h2()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h3()", (), BYTES32, (words(0x15734b04fc03dbd2126e6c2b8eb85fdae90a1ea98f26042186473bd06940d109),)),
    ("h4()", (), BYTES32, (words(0xc1f6e3b42d64c5802da7d41acd7f7815a515a9cc7c27b631f646811154129062),)),
    ("h5()", (), BYTES32, (words(0xb18da2c96c955c882d3d0900d45630079482f57fa914164327baf6a3731b666f),)),
    ("h6()", (), BYTES32, (words(0xc1f6e3b42d64c5802da7d41acd7f7815a515a9cc7c27b631f646811154129062),)),
    ("h7()", (), BYTES32, (words(0x4ee4f104368f96cbb64447873593991c97a64f825ff3f22cec54b9956ab6d6c7),)),
    ("h8()", (), BYTES32, (words(0xb18da2c96c955c882d3d0900d45630079482f57fa914164327baf6a3731b666f),)),
    ("h9()", (), BYTES32, (words(0x45e69debb29b0aedf34c9bf747236be5c2009611b597c9853d4b084922bd6155),)),
    ("h10()", (), BYTES32, (words(0xb18da2c96c955c882d3d0900d45630079482f57fa914164327baf6a3731b666f),)),
    ("h11()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h12()", (), BYTES32, (words(0x4ee4f104368f96cbb64447873593991c97a64f825ff3f22cec54b9956ab6d6c7),)),
    ("h13()", (), BYTES32, (words(0xc1f6e3b42d64c5802da7d41acd7f7815a515a9cc7c27b631f646811154129062),)),
    ("h14()", (), BYTES32, (words(0xe9985b28651fb1563b710e7de1e6d3b1eb26f6ee2a52817f5a5c9508f3c530fd),)),
    ("h15()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
)

YUL_EDGE_VALUES_ZERO_DIVISOR_FOLDED_3 = (  # signature, arguments, result types, results
    ("h0()", (), BYTES32, (words(0xc1f6e3b42d64c5802da7d41acd7f7815a515a9cc7c27b631f646811154129062),)),
    ("h1()", (), BYTES32, (words(0xc1f6e3b42d64c5802da7d41acd7f7815a515a9cc7c27b631f646811154129062),)),
    ("h2()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h3()", (), BYTES32, (words(0xab0d6a3641ee7d370ae98c71933c6e3577d7a8667dbabe086d2da0d7cbb45f8a),)),
    ("h4()", (), BYTES32, (words(0xc1f6e3b42d64c5802da7d41acd7f7815a515a9cc7c27b631f646811154129062),)),
    ("h5()", (), BYTES32, (words(0xb18da2c96c955c882d3d0900d45630079482f57fa914164327baf6a3731b666f),)),
    ("h6()", (), BYTES32, (words(0xcd6119db119e51a09f2cee2ef3ee9b9ecb60a0ea4489913a61aae69756f86172),)),
    ("h7()", (), BYTES32, (words(0xcc45f3b1a0229415ebd141f178cb1a6f321fe538ec9d0822a914f7da22f2f509),)),
    ("h8()", (), BYTES32, (words(0x729c751d5b9a5e434430df931d07b5bfdebcf37fdcddaea2f42f230d450a7986),)),
    ("h9()", (), BYTES32, (words(0xe57bfdb3d33e22b3980400a8c5fe6cc872e5a682b3d67c7137e40a9c288f1368),)),
    ("h10()", (), BYTES32, (words(0x400f1d4325acac4deceea06f8ed6545183c4231cbd8b434d861d4b31b9b38771),)),
    ("h11()", (), BYTES32, (words(0x5b4c66fc3b220e15bf0616a04f4314f88e9c70b5270f5c8d4813e3a94a9f5041),)),
    ("h12()", (), BYTES32, (words(0xfbe092906a40efca9481369083b0d374b5c72d088fc2ef100414b3903d74703b),)),
    ("h13()", (), BYTES32, (words(0xa50a440282240b14a757999bb281c803255543114a256e9fd19334bb2b3ad166),)),
)


RUNS = (  # fixture, contract, calls
    pytest.param("evm/yul_edge_values_arithmetic", "YulEdgeValuesArithmetic", YUL_EDGE_VALUES_ARITHMETIC,
     id="yul_edge_values_arithmetic-evm-via-ir"),
    pytest.param("evm/yul_edge_values_comparison_bitwise_shift", "YulEdgeValuesComparisonBitwiseShift",
     YUL_EDGE_VALUES_COMPARISON_BITWISE_SHIFT, id="yul_edge_values_comparison_bitwise_shift-evm-via-ir"),
    pytest.param("evm/yul_edge_values_byte_exp_modular", "YulEdgeValuesByteExpModular",
     YUL_EDGE_VALUES_BYTE_EXP_MODULAR, id="yul_edge_values_byte_exp_modular-evm-via-ir"),
    pytest.param("evm/yul_edge_values_constant_operand_1", "YulEdgeValuesConstantOperand1",
     YUL_EDGE_VALUES_CONSTANT_OPERAND_1, id="yul_edge_values_constant_operand_1-evm-via-ir"),
    pytest.param("evm/yul_edge_values_constant_operand_2", "YulEdgeValuesConstantOperand2",
     YUL_EDGE_VALUES_CONSTANT_OPERAND_2, id="yul_edge_values_constant_operand_2-evm-via-ir"),
    pytest.param("evm/yul_edge_values_constant_operand_3", "YulEdgeValuesConstantOperand3",
     YUL_EDGE_VALUES_CONSTANT_OPERAND_3, id="yul_edge_values_constant_operand_3-evm-via-ir"),
    pytest.param("evm/yul_edge_values_zero_divisor_folded_1", "YulEdgeValuesZeroDivisorFolded1",
     YUL_EDGE_VALUES_ZERO_DIVISOR_FOLDED_1, id="yul_edge_values_zero_divisor_folded_1-evm-via-ir"),
    pytest.param("evm/yul_edge_values_zero_divisor_folded_2", "YulEdgeValuesZeroDivisorFolded2",
     YUL_EDGE_VALUES_ZERO_DIVISOR_FOLDED_2, id="yul_edge_values_zero_divisor_folded_2-evm-via-ir"),
    pytest.param("evm/yul_edge_values_zero_divisor_folded_3", "YulEdgeValuesZeroDivisorFolded3",
     YUL_EDGE_VALUES_ZERO_DIVISOR_FOLDED_3, id="yul_edge_values_zero_divisor_folded_3-evm-via-ir"),
)


@pytest.mark.parametrize("fixture, contract, cases", RUNS)
def test_yul_builtin_edge_values(harness, fixture, contract, cases):
    app = harness.deploy(compile_app(harness, fixture, True, "evm"), contract)
    wrong = []
    for sig, args, kinds, values in cases:
        try:
            got = evm_call(harness, app, sig, args, kinds, extra_fee=400_000, budget_pool=16)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])

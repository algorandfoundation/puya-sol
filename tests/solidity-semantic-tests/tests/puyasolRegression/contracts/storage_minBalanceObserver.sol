pragma solidity >=0.8.0;
import {Global, Account} from "libs/AVM.sol";
contract StorageObserver {
    uint256 x;
    function observe() external returns (uint64 m) {
        x = 1;
        m = Account.minBalance(Global.currentApplicationAddress());
        x = 0;
    }
    function observeBetweenCall() external returns (uint64 m) {
        x = 1;
        m = middle();
        x = 0;
    }
    function middle() internal view returns (uint64) {
        return Account.minBalance(Global.currentApplicationAddress());
    }
    function arithmetic(uint256 v) external { x = v; uint256 w = v * 3 + 1; x = w; }
}

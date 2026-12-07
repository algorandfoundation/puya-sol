// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

/// AAVE-UROS JOINT REPLAY stand-in for a Chainlink-style price feed, identical on both legs. The replay
/// pushes the feed's historical answer (sampled on mainnet) through setAnswer at the same points on both
/// legs. updatedAt is the current block time so staleness checks behave like a live feed.
contract StandInAggregator {
  uint8 public decimals;
  int256 public answer;
  string public description;

  constructor(uint8 decimals_, int256 answer_, string memory description_) {
    decimals = decimals_;
    answer = answer_;
    description = description_;
  }

  function setAnswer(int256 answer_) external {
    answer = answer_;
  }

  function latestAnswer() external view returns (int256) {
    return answer;
  }

  function latestRoundData() external view returns (uint80, int256, uint256, uint256, uint80) {
    return (1, answer, block.timestamp, block.timestamp, 1);
  }
}

/******************************************************************************
 * Copyright (C) 2025 dozecat. All rights reserved.
 * SPDX-License-Identifier: MIT
 *
 * @file        axis_master.hpp
 * @brief       AXI4-Stream VIP (Verification IP)
 * @see         https://github.com/dozecat/vaxivip
 *
 * @details     This module implements the VIP for AXI4-Stream protocol verification.
 *
 * Modification History:
 * Ver   Who  Date        Changes
 * ----  ---- ----------  -----------------------------------------------------
 * 1.0        2025/12/30  Initial release (Separated from axis.hpp)
 ******************************************************************************/

#ifndef AXIS_MASTER_HPP
#define AXIS_MASTER_HPP

#include "axis_ptr.hpp"
#include "log.hpp"
#include <algorithm>
#include <cstring>
#include <queue>
#include <utility>

/// @brief AXI4-Stream Master BFM
template <
    uint32_t DATA_WIDTH = 64,
    uint32_t ID_WIDTH = 8,
    uint32_t DEST_WIDTH = 1,
    uint32_t USER_WIDTH = 1
>
class axis_master {
public:
    Log log;
    std::vector<uint8_t> tx_buf;            ///< Current transaction buffer (empty while idle)
    std::queue<std::vector<uint8_t>> tx_queue;///< Queue of pending transactions
    axis_master_ptr<DATA_WIDTH, ID_WIDTH, DEST_WIDTH, USER_WIDTH> port;       ///< Interface signal pointers

    /// @brief Constructor
    axis_master(axis_master_ptr<DATA_WIDTH, ID_WIDTH, DEST_WIDTH, USER_WIDTH> port):port(port) {
        clear();
        tx_active = false;
        tx_beat_count = 0;
        tx_len = 0;
        tx_id = 0;
        tx_dest = 0;
        tx_user = 0;
        tx_sof = false;

        tready_i = false;
    }

    /// @brief Reset all signals
    void clear() {
        txdata_clr();
    }

    /// @brief Destructor
    ~axis_master() = default;

    /// @brief Send data through AXI Stream
    /// @param id Transaction ID
    /// @param dest Transaction Destination
    /// @param user Transaction User Data
    /// @param sof Assert TUSER[0] at Start of Frame
    void send(std::vector<uint8_t> data, uint32_t id = 0, uint32_t dest = 0, uint32_t user = 0, bool sof = false) {
        if (data.empty()) return;
        tx_queue.push(std::move(data));
        tx_id_queue.push(id);
        tx_dest_queue.push(dest);
        tx_user_queue.push(user);
        tx_sof_queue.push(sof);
    }

    /// @brief Get the current TREADY state
    bool get_tready() {
        return tready_i;
    }

    /// @brief Cycle tick
    void update_input() {
        tready_i = *(port.tready);
    }

    void update_output() {
        // Transmit Channel
        if (!tx_active && !tx_queue.empty()) {
            tx_active = true;
            tx_beat_count = 0;

            // Start the next packet. TVALID is driven here and never waits
            // for TREADY.
            tx_buf = std::move(tx_queue.front());
            tx_queue.pop();
            tx_id   = tx_id_queue.front();   tx_id_queue.pop();
            tx_dest = tx_dest_queue.front(); tx_dest_queue.pop();
            tx_user = tx_user_queue.front(); tx_user_queue.pop();
            tx_sof  = tx_sof_queue.front();  tx_sof_queue.pop();

            const size_t bytes_per_beat = (DATA_WIDTH + 7) / 8;
            tx_len = (tx_buf.size() + bytes_per_beat - 1) / bytes_per_beat - 1;

            txdata_set(tx_buf, 0, (tx_len == 0));
        } else if (tx_active) {
            // T Handshake
            if (tready_i && *(port.tvalid)) {
                tx_beat_count++;
                if (tx_beat_count > tx_len) {
                    txdata_clr();
                    tx_active = false; // Packet done
                    log.info("[AXIS-MST] SEND success !");
                    log.info("SIZE:", std::dec, tx_buf.size());
                    log.hexdump(tx_buf, 0);
                    tx_buf.clear(); // Transaction done
                } else {
                    // Next beat
                    txdata_set(tx_buf, tx_beat_count, (tx_beat_count == tx_len));
                }
            }
        }
    }

private:
    std::queue<uint32_t> tx_id_queue;         ///< Queue of pending transaction IDs
    std::queue<uint32_t> tx_dest_queue;       ///< Queue of pending transaction DESTs
    std::queue<uint32_t> tx_user_queue;       ///< Queue of pending transaction USERs
    std::queue<bool> tx_sof_queue;            ///< Queue of pending SOF flags

    uint32_t tx_id;                         ///< Current transaction ID
    uint32_t tx_dest;                       ///< Current transaction DEST
    uint32_t tx_user;                       ///< Current transaction USER
    bool tx_sof;                            ///< Current transaction SOF flag

    // Registered Input Signals
    bool tready_i;

    // Transaction state (like wr_active / w_beat_count in axi_master)
    bool tx_active;                         ///< A packet is in flight
    uint32_t tx_beat_count;                 ///< Index of the beat currently driven
    uint32_t tx_len;                        ///< Packet length (0-based, so 0 means 1 beat)

    // Internal helpers
    /// @brief Drive one beat of a transaction
    void txdata_set(const std::vector<uint8_t>& data, uint32_t beat, bool last) {
        const size_t bytes_per_beat = (DATA_WIDTH + 7) / 8;
        const size_t start_idx = beat * bytes_per_beat;
        const size_t n = std::min(data.size() - start_idx, bytes_per_beat);

        std::memcpy(port.tdata, data.data() + start_idx, n);

        *(port.tkeep)  = ~0ull >> (64 - n); // n low bits set, 1 <= n <= bytes_per_beat
        *(port.tid)    = tx_id;
        *(port.tdest)  = tx_dest;
        // handle SOF on TUSER[0]
        *(port.tuser)  = (beat == 0 && tx_sof) ? (tx_user | 0x1) : tx_user;
        *(port.tvalid) = true;
        *(port.tlast)  = last;
    }

    /// @brief Deassert TVALID and clear the beat signals
    void txdata_clr() {
        *(port.tkeep)  = 0;
        *(port.tvalid) = false;
        *(port.tlast)  = false;
    }
};

#endif

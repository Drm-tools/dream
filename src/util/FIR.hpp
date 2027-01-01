#pragma once
#include <array>
#include <algorithm>
#include <cstddef>
#include <type_traits>
#include <vector>
#include <stdexcept>
/*
 * Copyright (C) 2026 Ádám Kiss <Hungary, 6720 Szeged, Árpád tér 2.>
 * Copyright (C) 2026 László Baráth <Hungary, 1111 Budapest, Egry József utca 18.>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * To cite the original source of this file's FIR implementation: Kiss, Á., & Baráth, L. (2026). Vulkan alapú számításhatékony FL2K kijátszó szoftver ARM rendszerekhez. University of Szeged. https://doi.org/10.82570/SZTE_Datarepo_37eem-akr04
 *
 * Modified 2027-01-01 by Ádám Kiss: Small fixes and adaptation; extend with delay line
 * For further changes, see the git commit history.
 *
 */

namespace fir{

//Resample an array if every second coefficient is zero
template<std::size_t offset = 0, bool reversed = false, typename T, std::size_t N>
constexpr std::array<T, (N - offset + 1) / 2> every_second(const T (&in)[N])
{
	static_assert(offset < 2, "offset must be 0 (even samples) or 1 (odd samples).");
	static_assert(N > offset, "The input array is too short.");

	std::array<T, (N - offset + 1) / 2> out{};
	for (std::size_t i = 0; i < out.size(); ++i)
		out[reversed ? out.size() - 1 - i : i] = in[offset + 2 * i];
	return out;
}

template<std::size_t length, typename sample_type, std::size_t coeff_raster = 1> //sample_type = float provides more SIMD lanes than a double on everyday platforms; coeff_raster: number of zero fills between every coefficient !plus one!
class fir_filter_null_padded_coeffs {
	static constexpr std::size_t roundUp4(std::size_t n) noexcept
	{
		return (n + 3) & ~std::size_t{3};
	}

	alignas(32) std::array<sample_type, roundUp4(length)> coeffs; //SIMD lane length optimization
	std::array<sample_type, length * 2 * coeff_raster> history;
	std::size_t head;

public:
	fir_filter_null_padded_coeffs() = delete;
	fir_filter_null_padded_coeffs(const fir_filter_null_padded_coeffs&) = delete;
	void operator=(const fir_filter_null_padded_coeffs&) = delete;
	explicit fir_filter_null_padded_coeffs(const std::array<float, length>& b) : head( (length * coeff_raster ) - 1) {
		static_assert(length>0, "No zero length FIR filter can be implemented.");
		static_assert(std::is_floating_point_v<sample_type>, "sample_type must be floating point");
		static_assert(coeff_raster > 0, "coeff_raster must be at least 1.");
		auto tail = std::copy(b.begin(), b.end(), coeffs.begin());
		std::fill(tail, coeffs.end(), sample_type{});
		history.fill(0.0);
	}

	inline void put(const sample_type in) {
		const static constexpr std::size_t compensted_length = length * coeff_raster;

		if constexpr (length > 0 && (compensted_length  & (compensted_length  - 1)) == 0 ) //length is power of two
		{
			static constexpr std::size_t MASK = compensted_length - 1;
			head = (head - 1) & MASK;
		} else
		{
			head = (head == 0 ? compensted_length : head) - 1;
		}
		history[head] = in;
		history[head + compensted_length] = in;
	}

	inline void operator<<(const sample_type in){
		this->put(in);
	}

	inline sample_type get_result() const {
		sample_type acc = 0;
		const sample_type* __restrict c_ptr = coeffs.data();
		const sample_type* __restrict h_ptr = &history[head];

		// The compiler can now easily auto-vectorize this loop
		// Use -fopenmp-simd in compile flags
		#pragma omp simd reduction(+:acc)
		for (std::size_t i = 0; i < length; ++i) {
			acc += c_ptr[i] * h_ptr[i * coeff_raster];
		}
		return acc;
	}


	void reset() { history.fill(sample_type{}); head = length * coeff_raster - 1; }
};

template<typename sample_type, std::size_t delay>
class delay_line{
	std::array<sample_type, delay> arr;
	std::size_t index;
public:
	delay_line(): index{0}
	{
		static_assert(delay>0, "Delay should be at least one sample");
		arr.fill(sample_type{});
	}
	delay_line(const delay_line&) = delete;
	void operator=(delay_line) = delete;

	sample_type operator<<(const sample_type in){
		const sample_type ret = arr[index];
		arr[index] = in;
		index = index == 0 ? delay -1 : index - 1;
		return ret;
	}

	void reset() { arr.fill(sample_type{}); index = 0; }
};

template<typename sample_type>
class dynamic_delay_line {
    std::vector<sample_type> arr;
    std::size_t index;

public:
	explicit dynamic_delay_line(): arr(1, sample_type{}), index{0} {}

    explicit dynamic_delay_line(std::size_t delay)
        : arr(delay, sample_type{}), index{0}
    {
        if (delay == 0) {
            throw std::invalid_argument("delay length must be greater than 0");
        }
    }

    dynamic_delay_line(const dynamic_delay_line&) = delete;
    dynamic_delay_line& operator=(const dynamic_delay_line&) = delete;

    // Optional: allow moving since std::vector handles it cleanly
    dynamic_delay_line(dynamic_delay_line&&) noexcept = default;
    dynamic_delay_line& operator=(dynamic_delay_line&&) noexcept = default;

    void Add(const sample_type in){
		arr[index] = in;
		index = (index == 0) ? (arr.size() - 1) : (index - 1);
	}

    sample_type operator<<(const sample_type in) {
        const sample_type ret = arr[index];
        this->Add(in);
        return ret;
    }

	sample_type Get() const {
		const sample_type ret = arr[index];
		return ret;
	}

    void reset() {
        std::fill(arr.begin(), arr.end(), sample_type{});
        index = 0;
    }

    std::size_t size() const noexcept { return arr.size(); }
};

}

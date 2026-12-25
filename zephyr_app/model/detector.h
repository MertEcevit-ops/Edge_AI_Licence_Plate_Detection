/**
  ******************************************************************************
  * @file    detector.h
  * @author  STEdgeAI
  * @date    2026-12-26 00:57:44
  * @brief   Minimal description of the generated c-implemention of the network
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  ******************************************************************************
  */
#ifndef LL_ATON_DETECTOR_H
#define LL_ATON_DETECTOR_H

/******************************************************************************/
#define LL_ATON_DETECTOR_C_MODEL_NAME        "detector"
#define LL_ATON_DETECTOR_ORIGIN_MODEL_NAME   "detector_int8"

/************************** USER ALLOCATED IOs ********************************/
#define LL_ATON_DETECTOR_USER_ALLOCATED_INPUTS   (1)  // Number of input buffers not allocated by the compiler
// No user allocated outputs

/************************** INPUTS ********************************************/
#define LL_ATON_DETECTOR_IN_NUM        (1)    // Total number of input buffers
// Input buffer 1 -- Input_0_out_0
#define LL_ATON_DETECTOR_IN_1_ALIGNMENT   (32)
#define LL_ATON_DETECTOR_IN_1_SIZE_BYTES  (414720)

/************************** OUTPUTS *******************************************/
#define LL_ATON_DETECTOR_OUT_NUM        (6)    // Total number of output buffers
// Output buffer 1 -- Transpose_515_out_0
#define LL_ATON_DETECTOR_OUT_1_ALIGNMENT   (32)
#define LL_ATON_DETECTOR_OUT_1_SIZE_BYTES  (138240)
// Output buffer 2 -- Transpose_496_out_0
#define LL_ATON_DETECTOR_OUT_2_ALIGNMENT   (32)
#define LL_ATON_DETECTOR_OUT_2_SIZE_BYTES  (2160)
// Output buffer 3 -- Transpose_477_out_0
#define LL_ATON_DETECTOR_OUT_3_ALIGNMENT   (32)
#define LL_ATON_DETECTOR_OUT_3_SIZE_BYTES  (34560)
// Output buffer 4 -- Transpose_458_out_0
#define LL_ATON_DETECTOR_OUT_4_ALIGNMENT   (32)
#define LL_ATON_DETECTOR_OUT_4_SIZE_BYTES  (540)
// Output buffer 5 -- Transpose_439_out_0
#define LL_ATON_DETECTOR_OUT_5_ALIGNMENT   (32)
#define LL_ATON_DETECTOR_OUT_5_SIZE_BYTES  (8640)
// Output buffer 6 -- Transpose_420_out_0
#define LL_ATON_DETECTOR_OUT_6_ALIGNMENT   (32)
#define LL_ATON_DETECTOR_OUT_6_SIZE_BYTES  (135)

#endif /* LL_ATON_DETECTOR_H */

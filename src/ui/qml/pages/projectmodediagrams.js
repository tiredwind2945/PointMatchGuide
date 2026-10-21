.pragma library

// Presentation coordinates for the four communication illustrations.
var drawings = {
    "station_remote_check": {
        "hardware": [
            [
                70,
                160,
                370,
                330,
                85,
                180,
                330
            ],
            [
                1090,
                150,
                410,
                265,
                1110,
                165,
                340
            ],
            [
                1110,
                500,
                400,
                405,
                1140,
                515,
                320
            ]
        ],
        "labels": [
            {
                "x": 56,
                "y": 116,
                "text": "站内远动校核",
                "kind": "title"
            },
            {
                "x": 760,
                "y": 210,
                "text": "IEC 61850 MMS",
                "kind": "protocol"
            },
            {
                "x": 760,
                "y": 243,
                "text": "模拟装置发点",
                "kind": "detail"
            },
            {
                "x": 760,
                "y": 370,
                "text": "IEC 104",
                "kind": "protocol"
            },
            {
                "x": 760,
                "y": 403,
                "text": "回传核对",
                "kind": "detail"
            },
            {
                "x": 760,
                "y": 568,
                "text": "IEC 61850 MMS",
                "kind": "protocol"
            },
            {
                "x": 760,
                "y": 601,
                "text": "数据报告",
                "kind": "detail"
            },
            {
                "x": 760,
                "y": 710,
                "text": "日志文件",
                "kind": "protocol"
            },
            {
                "x": 760,
                "y": 743,
                "text": "导入比对",
                "kind": "detail"
            },
            {
                "x": 232,
                "y": 515,
                "text": "本工具",
                "kind": "device"
            },
            {
                "x": 232,
                "y": 551,
                "text": "装置模拟 + 104 主站模拟",
                "kind": "detail"
            },
            {
                "x": 1280,
                "y": 449,
                "text": "通信网关机 / 远动机",
                "kind": "device"
            },
            {
                "x": 1280,
                "y": 485,
                "text": "MMS Client · 104 Server",
                "kind": "detail"
            },
            {
                "x": 1290,
                "y": 926,
                "text": "监控后台",
                "kind": "device"
            },
            {
                "x": 1290,
                "y": 962,
                "text": "MMS Client",
                "kind": "detail"
            },
            {
                "x": 56,
                "y": 995,
                "text": "图示遥信 / 遥测主流程；后台核对通过日志文件完成",
                "kind": "note"
            }
        ],
        "wires": [
            {
                "path": "M350 258H1100",
                "returned": false,
                "offline": false,
                "endX": 1100,
                "endY": 258,
                "angle": 0
            },
            {
                "path": "M1100 325H395",
                "returned": true,
                "offline": false,
                "endX": 395,
                "endY": 325,
                "angle": 180
            },
            {
                "path": "M415 435H490V565Q490 620 545 620H1118",
                "returned": false,
                "offline": false,
                "endX": 1118,
                "endY": 620,
                "angle": 0
            },
            {
                "path": "M1167 762H485Q440 762 440 717V475Q440 455 420 455",
                "returned": true,
                "offline": true,
                "endX": 420,
                "endY": 455,
                "angle": 180
            }
        ],
        "panels": []
    },
    "master_station_simulation": {
        "hardware": [
            [
                35,
                218,
                460,
                360,
                65,
                250,
                305
            ],
            [
                550,
                270,
                200,
                270,
                575,
                290,
                130
            ],
            [
                855,
                260,
                230,
                280,
                910,
                275,
                150
            ],
            [
                1120,
                170,
                390,
                395,
                1210,
                220,
                270
            ],
            [
                535,
                610,
                335,
                295,
                510,
                610,
                280
            ]
        ],
        "labels": [
            {
                "x": 56,
                "y": 116,
                "text": "主站模拟预验收",
                "kind": "title"
            },
            {
                "x": 463,
                "y": 333,
                "text": "实际加量",
                "kind": "protocol"
            },
            {
                "x": 792,
                "y": 333,
                "text": "现场通信",
                "kind": "protocol"
            },
            {
                "x": 1130,
                "y": 333,
                "text": "IEC 104",
                "kind": "protocol"
            },
            {
                "x": 220,
                "y": 539,
                "text": "继保测试仪",
                "kind": "device"
            },
            {
                "x": 625,
                "y": 539,
                "text": "真实间隔层装置",
                "kind": "device"
            },
            {
                "x": 977,
                "y": 539,
                "text": "通信网关机 / 远动机",
                "kind": "device"
            },
            {
                "x": 977,
                "y": 575,
                "text": "104 Server",
                "kind": "detail"
            },
            {
                "x": 1315,
                "y": 539,
                "text": "本工具",
                "kind": "device"
            },
            {
                "x": 1315,
                "y": 575,
                "text": "104 主站模拟 · Client",
                "kind": "detail"
            },
            {
                "x": 650,
                "y": 900,
                "text": "监控后台",
                "kind": "device"
            },
            {
                "x": 650,
                "y": 936,
                "text": "现场显示核对",
                "kind": "detail"
            },
            {
                "x": 1030,
                "y": 720,
                "text": "后台接线按现场配置",
                "kind": "detail"
            },
            {
                "x": 65,
                "y": 978,
                "text": "真实装置发点，人工确认结果",
                "kind": "note"
            }
        ],
        "wires": [
            {
                "path": "M377 370H548",
                "returned": false,
                "offline": false,
                "endX": 548,
                "endY": 370,
                "angle": 0
            },
            {
                "path": "M699 370H884",
                "returned": false,
                "offline": false,
                "endX": 884,
                "endY": 370,
                "angle": 0
            },
            {
                "path": "M1044 370H1213",
                "returned": false,
                "offline": false,
                "endX": 1213,
                "endY": 370,
                "angle": 0
            }
        ],
        "panels": []
    },
    "master_station_point_match": {
        "hardware": [
            [
                10,
                335,
                465,
                445,
                30,
                365,
                340
            ],
            [
                510,
                315,
                545,
                490,
                580,
                350,
                390
            ],
            [
                1070,
                440,
                455,
                320,
                1190,
                430,
                330
            ]
        ],
        "labels": [
            {
                "x": 56,
                "y": 116,
                "text": "主厂站自动对点",
                "kind": "title"
            },
            {
                "x": 497,
                "y": 470,
                "text": "IEC 104",
                "kind": "protocol"
            },
            {
                "x": 497,
                "y": 503,
                "text": "初始化 / 测试值",
                "kind": "detail"
            },
            {
                "x": 1063,
                "y": 470,
                "text": "IEC 61850 MMS",
                "kind": "protocol"
            },
            {
                "x": 1063,
                "y": 503,
                "text": "模拟 IED 报告",
                "kind": "detail"
            },
            {
                "x": 220,
                "y": 292,
                "text": "主站对点模块",
                "kind": "device"
            },
            {
                "x": 220,
                "y": 328,
                "text": "104 Server",
                "kind": "detail"
            },
            {
                "x": 775,
                "y": 276,
                "text": "本工具",
                "kind": "device"
            },
            {
                "x": 775,
                "y": 312,
                "text": "104 Client · MMS Server",
                "kind": "detail"
            },
            {
                "x": 1353,
                "y": 306,
                "text": "通信网关机 / 远动机",
                "kind": "device"
            },
            {
                "x": 1353,
                "y": 342,
                "text": "MMS Client",
                "kind": "detail"
            },
            {
                "x": 777,
                "y": 753,
                "text": "按点表映射更新模型",
                "kind": "detail"
            },
            {
                "x": 65,
                "y": 955,
                "text": "图示本工具的接收与转发；主站侧另行判定验收",
                "kind": "note"
            }
        ],
        "wires": [
            {
                "path": "M380 538H570",
                "returned": false,
                "offline": false,
                "endX": 570,
                "endY": 538,
                "angle": 0
            },
            {
                "path": "M980 538H1176",
                "returned": false,
                "offline": false,
                "endX": 1176,
                "endY": 538,
                "angle": 0
            }
        ],
        "panels": []
    },
    "sequence_forwarding": {
        "hardware": [
            [
                530,
                250,
                475,
                465,
                570,
                295,
                390
            ],
            [
                1090,
                390,
                420,
                310,
                1180,
                420,
                300
            ]
        ],
        "labels": [
            {
                "x": 56,
                "y": 116,
                "text": "顺序转发模式",
                "kind": "title"
            },
            {
                "x": 207,
                "y": 327,
                "text": "RCD 同类型点序",
                "kind": "protocol"
            },
            {
                "x": 207,
                "y": 381,
                "text": "01    RCD_001",
                "kind": "detail"
            },
            {
                "x": 207,
                "y": 424,
                "text": "02    RCD_002",
                "kind": "detail"
            },
            {
                "x": 207,
                "y": 467,
                "text": "03    RCD_003",
                "kind": "detail"
            },
            {
                "x": 207,
                "y": 510,
                "text": "04    RCD_004",
                "kind": "detail"
            },
            {
                "x": 207,
                "y": 553,
                "text": "05    RCD_005",
                "kind": "detail"
            },
            {
                "x": 207,
                "y": 596,
                "text": "06    RCD_006",
                "kind": "detail"
            },
            {
                "x": 443,
                "y": 449,
                "text": "本机读取",
                "kind": "protocol"
            },
            {
                "x": 1070,
                "y": 426,
                "text": "IEC 61850 MMS",
                "kind": "protocol"
            },
            {
                "x": 1070,
                "y": 459,
                "text": "数据报告",
                "kind": "detail"
            },
            {
                "x": 208,
                "y": 708,
                "text": "保留原点序",
                "kind": "detail"
            },
            {
                "x": 783,
                "y": 228,
                "text": "人工逐点触发",
                "kind": "device"
            },
            {
                "x": 770,
                "y": 755,
                "text": "本工具",
                "kind": "device"
            },
            {
                "x": 770,
                "y": 791,
                "text": "模拟 IED · MMS Server",
                "kind": "detail"
            },
            {
                "x": 1310,
                "y": 755,
                "text": "通信网关机 / 远动机",
                "kind": "device"
            },
            {
                "x": 1310,
                "y": 791,
                "text": "MMS Client",
                "kind": "detail"
            },
            {
                "x": 65,
                "y": 978,
                "text": "人工逐点操作，不自动连续发送；不建立 104 连接",
                "kind": "note"
            }
        ],
        "wires": [
            {
                "path": "M354 480H526",
                "returned": false,
                "offline": true,
                "endX": 526,
                "endY": 480,
                "angle": 0
            },
            {
                "path": "M970 480H1168",
                "returned": false,
                "offline": false,
                "endX": 1168,
                "endY": 480,
                "angle": 0
            }
        ],
        "panels": [
            {
                "x": 68,
                "y": 282,
                "width": 278,
                "height": 382,
                "radius": 16,
                "selected": false
            },
            {
                "x": 82,
                "y": 438,
                "width": 250,
                "height": 43,
                "radius": 6,
                "selected": true
            },
            {
                "x": 638,
                "y": 190,
                "width": 290,
                "height": 58,
                "radius": 29,
                "selected": false
            }
        ]
    }
};

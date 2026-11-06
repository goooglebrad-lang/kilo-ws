# LLM Info

## DeepSeek

### Models

| Model | Description |
| --- | --- |
| `deepseek-flash` | Fast, low-cost general-purpose model (DeepSeek-V4.1-Flash-1017). 1M token context, up to 384K output tokens. Supports non-thinking and thinking (default) modes, vision, JSON output, tool calls, Responses API, Anthropic API, and FIM completion in non-thinking mode. Legacy names `deepseek-v4-flash` and `deepseek-v4-flash-vision-exp` are still accepted and served by this model. |
| `deepseek-v4-pro` | Higher-capability flagship model (DeepSeek-V4-Pro-0813) for complex reasoning and agentic workloads. 1M token context, up to 384K output tokens. Thinking mode by default, JSON output, tool calls, Responses API, Anthropic API, and FIM completion in non-thinking mode. Vision is not supported. |

### Pricing

Prices are per 1M tokens (USD). Off-peak rates are half of the peak rates.

| Model | Input (cache hit), off-peak | Input (cache hit), peak | Input (cache miss), off-peak | Input (cache miss), peak | Output, off-peak | Output, peak |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| deepseek-flash | $0.003 | $0.006 | $0.15 | $0.30 | $0.60 | $1.20 |
| deepseek-v4-pro | $0.022 | $0.044 | $0.66 | $1.32 | $1.98 | $3.96 |

### Search & Fetch

| API | Unit | Price |
| --- | --- | ---: |
| Search | Per 1,000 successful requests | $0.75 |
| Fetch | Per 1,000 successful requests | $0.75 |

### Peak hours

Peak hours are 01:00–04:00 and 06:00–10:00 UTC, Monday through Friday, excluding Chinese public holidays. All other hours are off-peak, including weekends and Chinese public holidays in full.

### 🕒 Off-peak periods by Moscow time

| Period | Time (MSK) | Note |
| --- | --- | --- |
| Weekdays, night and evening | 00:00–04:00 | Before the morning peak starts |
| Weekdays, morning | 07:00–09:00 | Gap between the two peak intervals |
| Weekdays, day and evening | 13:00–24:00 | After the daytime peak ends |
| Weekends (Sat, Sun) | All day | Off-peak for the whole day |
| Chinese public holidays | All day | Off-peak for the whole day |

## OpenAI GPT

### Main models

| Model | Description |
| --- | --- |
| `gpt-6-astra` | Flagship GPT-6 model for the most demanding reasoning, coding, and agentic tasks. Highest quality and highest price in the lineup. |
| `gpt-6.1-sol` | Front-tier GPT-6.1 model: strong capability at a fraction of Astra's price, suited to production workloads. |
| `gpt-6.1-terra` | Balanced GPT-6.1 model between Sol and Luna, aimed at cost-efficient everyday use. |
| `gpt-6-luna` | Smallest and cheapest GPT-6 model, intended for high-throughput simple tasks. |
| `gpt-6-sol` | Previous-generation GPT-6 frontier model; largely superseded by GPT-6.1 Sol. |
| `gpt-5.6-sol` | GPT-5.6 frontier model for complex reasoning and coding. |
| `gpt-5.6-terra` | GPT-5.6 mid-tier model balancing quality and cost. |
| `gpt-5.6-luna` | GPT-5.6 lightweight model for high-volume, low-complexity tasks. |
| `gpt-5.5` / `gpt-5.5-pro` | Previous flagship family; Pro targets the hardest reasoning workloads. |
| `gpt-5.4` / `gpt-5.4-pro` | Older flagship family with mini and nano variants for cheaper tiers. |
| `gpt-5.4-mini` / `gpt-5.4-nano` | Small, low-cost GPT-5.4 variants for latency- and cost-sensitive tasks. |

### Standard pricing

Prices are per 1M tokens (USD). Short context is up to 272K input tokens; long context is above 272K. Batch pricing is 50% off standard; Fast mode is 2x standard.

| Model | Short input | Short output | Short cached input | Long input | Long output | Long cached input |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| gpt-6-astra | $10.00 | $50.00 | $1.00 | $20.00 | $75.00 | $2.00 |
| gpt-6.1-sol | $2.00 | $10.00 | $0.10 | $4.00 | $15.00 | $0.20 |
| gpt-6.1-terra | $1.00 | $5.00 | $0.05 | $2.00 | $7.50 | $0.10 |
| gpt-6-luna | $0.10 | $0.50 | $0.01 | $0.20 | $0.75 | $0.02 |
| gpt-6-sol | $2.00 | $10.00 | $0.20 | $4.00 | $15.00 | $0.40 |
| gpt-5.6-sol | $4.00 | $20.00 | $0.40 | $8.00 | $30.00 | $0.80 |
| gpt-5.6-terra | $2.00 | $12.00 | $0.20 | $4.00 | $18.00 | $0.40 |
| gpt-5.6-luna | $0.20 | $1.20 | $0.02 | $0.40 | $1.80 | $0.04 |
| gpt-5.5 | $5.00 | $30.00 | $0.50 | $10.00 | $45.00 | $1.00 |
| gpt-5.5-pro | $30.00 | $180.00 | - | $60.00 | $270.00 | - |
| gpt-5.4 | $2.50 | $15.00 | $0.25 | $5.00 | $22.50 | $0.50 |
| gpt-5.4-pro | $30.00 | $180.00 | - | $60.00 | $270.00 | - |

| Model | Input | Output | Cached input |
| --- | ---: | ---: | ---: |
| gpt-5.4-mini | $0.75 | $4.50 | $0.075 |
| gpt-5.4-nano | $0.20 | $1.25 | $0.02 |
| gpt-5.2 | $1.75 | $14.00 | $0.175 |
| gpt-5.2-pro | $21.00 | $168.00 | - |
| gpt-5.1 | $1.25 | $10.00 | $0.125 |
| gpt-5 | $1.25 | $10.00 | $0.125 |
| gpt-5-mini | $0.25 | $2.00 | $0.025 |
| gpt-5-nano | $0.05 | $0.40 | $0.005 |
| gpt-5-pro | $15.00 | $120.00 | - |
| gpt-4.1 | $2.00 | $8.00 | $0.50 |
| gpt-4.1-mini | $0.40 | $1.60 | $0.10 |
| gpt-4o | $2.50 | $10.00 | $1.25 |
| gpt-4o-mini | $0.15 | $0.60 | $0.075 |
| o3 | $2.00 | $8.00 | $0.50 |
| o3-pro | $20.00 | $80.00 | - |

Notes:

- GPT-5.5 and GPT-5.4 rows apply to contexts under 272K tokens.
- GPT-5.6 Sol promotional pricing is available at least through November 21, 2026.
- Ultrafast pricing (4x standard) exists for `gpt-6-astra` and `gpt-6.1-sol`.
- Regional processing (data residency) endpoints carry a 10% uplift.
